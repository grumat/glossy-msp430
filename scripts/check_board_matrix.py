#!/usr/bin/env python3
"""Compile every board with every startup mode, and compare firmware sizes.

The startup mode is a compile-time setting, so an ordinary build exercises only
one of the board/mode combinations. This script checks them all:

  * each shared source is compiled (-fsyntax-only) for every board and mode;
  * combinations a board cannot support must be rejected, with the expected
    message (see REJECTED);
  * an undefined macro in an #if, such as a misspelled option, is an error in
    firmware files (bmt and CMSIS are not checked).

With --sizes it also builds the three release images (Meson, under build/) and
compares flash and RAM with scripts/firmware_sizes.json.

Exit code 0 = as expected, 1 = a difference, 2 = the script could not run.

Usage:
    python scripts/check_board_matrix.py                    # matrix only
    python scripts/check_board_matrix.py --sizes            # matrix + sizes
    python scripts/check_board_matrix.py --update-sizes     # record new sizes
"""
import argparse
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

from check_build_sync import MESON, ROOT, meson_cpp

# Meson target name -> target directory
BOARDS = {
    "bluepill": "target.bluepill",
    "g431kb": "target.bluepill.g431kb",
    "stlinv2": "target.stlinv2",
}

# Startup modes, as written in platform.h
MODES = [
    "kGdb",
    "kDetectJtag",
    "kDetectSbw",
    "kLaWaveform",
    "kTimDmaTiming",
    "kSbwTdoSettle",
    "kSbwLaWaveform",
]
MODE_PATTERN = re.compile(r"^(\s*\.startup\s*=\s*Startup::)\w+", re.MULTILINE)

NO_SBW = "this startup mode needs SBW, but the board has no SBW driver"
# Combinations that must not compile -> text the compiler has to report
REJECTED = {
    ("g431kb", "kDetectSbw"): NO_SBW,
    ("g431kb", "kSbwTdoSettle"): NO_SBW,
    ("g431kb", "kSbwLaWaveform"): NO_SBW,
    ("bluepill", "kTimDmaTiming"): "needs Board::DmaProbe",
}

SIZES = ROOT / "scripts" / "firmware_sizes.json"
# A third of the cores each for the matrix and for the release builds, which run
# at the same time: leaves the machine usable
JOBS = max(1, (os.cpu_count() or 3) // 3)


def find_tool(name: str) -> str:
    """Locate an ARM toolchain program on PATH or in the default SysGCC folder."""
    path = shutil.which(name) or shutil.which(name, path=r"C:\SysGCC\arm-eabi\bin")
    if not path:
        print(f"ERROR: {name} not found")
        sys.exit(2)
    return path


def meson_list(board: str, name: str) -> list[str]:
    """Read a literal string list from a target's meson.build."""
    text = (ROOT / BOARDS[board] / "meson.build").read_text(encoding="utf-8-sig")
    m = re.search(rf"^{name}\s*=\s*\[(.*?)\]", text, re.DOTALL | re.MULTILINE)
    if not m:
        print(f"ERROR: could not find `{name}` in {BOARDS[board]}/meson.build")
        sys.exit(2)
    return re.findall(r"'([^']+)'", m.group(1))


def make_platform(board: str, mode: str, folder: Path) -> None:
    """Write a copy of the board's platform.h that selects the given mode."""
    text = (ROOT / BOARDS[board] / "platform.h").read_text(encoding="utf-8-sig")
    text, count = MODE_PATTERN.subn(rf"\g<1>{mode}", text)
    if count != 1:
        print(f"ERROR: expected one startup setting in {BOARDS[board]}/platform.h, found {count}")
        sys.exit(2)
    folder.mkdir(parents=True)
    (folder / "platform.h").write_text(text, encoding="utf-8")


def check_matrix() -> bool:
    gxx = find_tool("arm-none-eabi-g++")
    sources = sorted(meson_cpp(MESON))

    with tempfile.TemporaryDirectory() as tmp:
        def compile_one(job):
            board, mode, source = job
            cmd = [
                gxx, *meson_list(board, "arm_args"), *meson_list(board, "firmware_defines"),
                "-DDEBUG=1", "-std=gnu++20", "-fno-exceptions", "-fno-rtti", "-Wundef", "-fsyntax-only",
                f"-I{Path(tmp) / board / mode}", "-IFirmware.shared", "-Ibmt/include", "-Icmsis",
                f"Firmware.shared/{source}",
            ]
            run = subprocess.run(cmd, cwd=ROOT, capture_output=True, text=True,
                                 encoding="utf-8", errors="replace")
            # Third-party headers test undefined macros on purpose
            undefined = [line for line in run.stderr.splitlines()
                         if "[-Wundef]" in line and not line.startswith(("bmt/", "cmsis/"))]
            errors = [line for line in run.stderr.splitlines() if "error:" in line]
            return job, bool(run.returncode or undefined), "\n".join(errors + undefined) or run.stderr

        combos = [(b, m) for b in BOARDS for m in MODES]
        for board, mode in combos:
            make_platform(board, mode, Path(tmp) / board / mode)
        jobs = [(b, m, s) for b, m in combos for s in sources]
        with ThreadPoolExecutor(JOBS) as pool:
            results = list(pool.map(compile_one, jobs))

    ok = True
    print("Board / startup mode matrix:")
    for combo in combos:
        failed = [(job[2], err) for job, rc, err in results if job[:2] == combo and rc]
        expected = REJECTED.get(combo)
        if expected is None:
            good, state = not failed, "compiles"
        else:
            good = any(expected in err for _, err in failed)
            state = "rejected, as expected"
        print(f"  {'ok  ' if good else 'FAIL'}  {combo[0]:<9} {combo[1]:<28} {state if good else ''}")
        if not good:
            ok = False
            if not failed:
                print(f"        expected an error containing: {expected}")
            for source, err in failed[:3]:
                first = err.strip().split("\n")[0][:200]
                print(f"        {source}: {first}")
    return ok


def build_size(board: str) -> dict[str, int]:
    """Build one release image and return its flash and RAM use in bytes."""
    folder = ROOT / "build" / f"sizes-{board}"
    env = dict(os.environ)
    env["PATH"] += os.pathsep + str(Path(find_tool("arm-none-eabi-g++")).parent)
    steps = []
    if not (folder / "build.ninja").exists():
        steps.append(["meson", "setup", str(folder), str(ROOT), "--cross-file",
                      str(ROOT / "cross" / "arm-none-eabi.ini"),
                      f"-Dtarget={board}", "--buildtype=release"])
    steps.append(["meson", "compile", "-C", str(folder), "-j", str(max(1, JOBS // len(BOARDS)))])
    for step in steps:
        run = subprocess.run(step, cwd=ROOT, env=env, capture_output=True, text=True,
                             encoding="utf-8", errors="replace")
        if run.returncode:
            raise RuntimeError(f"{board}: {' '.join(step[:2])} failed\n{run.stdout[-3000:]}{run.stderr[-1000:]}")
    elf = folder / BOARDS[board] / f"{BOARDS[board]}.elf"
    out = subprocess.run([find_tool("arm-none-eabi-size"), str(elf)], capture_output=True,
                         text=True, check=True).stdout
    text, data, bss = (int(v) for v in out.splitlines()[1].split()[:3])
    return {"flash": text + data, "ram": data + bss}


def build_all_sizes() -> dict[str, dict[str, int]]:
    """Build the release images in parallel; empty if a build fails."""
    try:
        with ThreadPoolExecutor(len(BOARDS)) as pool:
            return dict(zip(BOARDS, pool.map(build_size, BOARDS)))
    except RuntimeError as error:
        print(f"Release build FAIL  {error}")
        return {}


def check_sizes(sizes: dict[str, dict[str, int]], update: bool) -> bool:
    if not sizes:
        return False
    print("Release sizes in bytes (difference from baseline):")
    if update:
        SIZES.write_text(json.dumps(sizes, indent=4) + "\n", encoding="utf-8", newline="\r\n")
        print(f"  recorded in {SIZES.relative_to(ROOT)}")
    baseline = json.loads(SIZES.read_text(encoding="utf-8"))
    for board, now in sizes.items():
        text = ", ".join(f"{k} {v} ({v - baseline[board][k]:+d})" for k, v in now.items())
        print(f"  {'ok  ' if now == baseline[board] else 'DIFF'}  {board:<9} {text}")
    return sizes == baseline


def main() -> int:
    parser = argparse.ArgumentParser(description="Check every board with every startup mode.")
    parser.add_argument("--sizes", action="store_true", help="also compare release firmware sizes")
    parser.add_argument("--update-sizes", action="store_true", help="record the current sizes")
    args = parser.parse_args()

    with ThreadPoolExecutor(1) as pool:
        matrix = pool.submit(check_matrix)
        sizes = build_all_sizes() if args.sizes or args.update_sizes else None
        ok = matrix.result()
    if sizes is not None:
        ok &= check_sizes(sizes, args.update_sizes)
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
