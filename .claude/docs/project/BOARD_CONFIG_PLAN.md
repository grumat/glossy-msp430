# Board Configuration in C++ — Plan

Status: all phases are implemented. Not yet run on hardware, and not
yet built with VisualGDB. The patterns below were prototyped against the
real bmt headers with the project toolchain (GCC 15.2.1, `gnu++20`) on all three boards.

## Verdict

Yes, it is possible, with no code-size cost. `consteval` plays a supporting role, though.
The simplification comes from three things:

1. **One `Board` struct per target**, with a nested struct per subsystem (`Jtag`, `Sbw`,
   `Sense`, `Drive`, `DmaProbe`). A subsystem the board lacks is `NotFitted`.
2. **One shared header for the jiga**, because BluePill and BluePill-G431 are the same board
   with a different MCU and today carry two copies of the same wiring.
3. **One `Validate<Board>()`** (`consteval`, `static_assert`, concepts) that rejects a bad
   combination with a readable message.

Macros do not disappear completely: `#if` cannot read a `constexpr` value. One gate stays
for the SBW source files until the G431 has SBW wiring (see "Limits").

## What hurt before

| Problem | Evidence |
|---|---|
| Duplicate wiring | `target.bluepill` has 255 lines of code and `target.bluepill.g431kb` 227 (comments stripped). They differ only in clocks, speed grades, ADC channel, PA4, one DMA trigger, default voltage, SWO speed, and the SBW and probe blocks |
| A setting is spread over three files | Values in `platform-defs.h`, defaults and derived flags in `stdproj.h`, selection in `platform.h` |
| Missing pieces surface far from the cause | `OPT_STARTUP_TIM_DMA_TIMING` on BluePill fails in `main.cpp` with `'kTimDmaTimer' was not declared`: that board never got the probe bundle |
| Typos are silent | `#if OPT_STARTPU == 4` compiles cleanly under `-Wall -Wextra`; only `-Wundef` reports it |
| Options with no real choice | `OPT_JTAG_IMPLEMENTATION` and `OPT_JTAG_TCLK_IMPLEMENTATION` have one working value; `OPT_JTAG_SPEED_SEL_` has no consumer; `OPT_BUFFER_LAYOUT_TRIPLE` is never selected |
| Comments drift from the setting | `target.bluepill/platform.h` says SBW is "kept OFF", while it is set to `OPT_SBW_IMPL_TIM` |

## Target design

### Files

| File | Content |
|---|---|
| `Firmware.shared/config/BoardConfig.h` | `Startup` enum, `Features`, `NotFitted`, concepts, `Validate()` |
| `Firmware.shared/config/JigaBoard.h` | Wiring common to BluePill and BluePill-G431: pins, pin groups, `DIS_*` buffers, `SetBusState()`, LEDs, PWM regulator |
| `target.*/platform.h` | Clock tree, `PeripheralEnabler`, speed grades, and what is specific to that board |

Pins stay **types**, as bmt needs them. Only plain values (speeds, voltages, flags) go into
`constexpr` data.

### What a target looks like

```cpp
struct Board
{
	static constexpr Features kFeatures{
		.startup = Startup::kGdb,
		.swo_Hz = 1125000,
	};
	struct Jtag : JigaJtag
	{
		static constexpr uint32_t kSpeeds_Hz[] = { 562500, 1125000, 2250000, 4500000, 9000000 };
		static constexpr Timer::Channel kTmsReload = Timer::Channel::k4;	// DMA1_CH4
	};
	using Sense = JigaSense<8>;		// ADC1 channel of PB0
	using Drive = JigaDrive<SysClk>;
	struct Sbw : JigaSbw { /* speeds, DMA triggers */ };
	using DmaProbe = NotFitted;
};
```

Defaults live in the `Features` member initializers, so a target names only what it changes.
That replaces the `#ifndef OPT_X / #define OPT_X` blocks in `stdproj.h`.

### Validation

`stdproj.h` calls `ValidateBoard<Board>()`. The members of `Board::Jtag` and
`Board::Sbw` are listed in the concepts `JtagWiring` and `SbwWiring`. The DMA checks read bmt's
own request-to-channel map, so they follow the MCU:

```cpp
using Reload = Timer::DmaChInfo<J::kTimer, J::kTmsReload>;
using SpiDma = Spi::DmaSpiInfo<J::kSpi>;
static_assert(AreDmaChannelsDistinct<Reload, typename SpiDma::Rx, typename SpiDma::Tx>(),
	"Board::Jtag: kTmsReload shares a DMA channel with the SPI");
```

The wiring of all three boards passes. Each of these is rejected with its own message:

- an SBW startup mode without SBW
- the timing probe without its resources
- a TMS reload on TIM1_CH1, which collides with SPI1_RX
- an `Sbw` struct with a missing member
- SBW triggers that share a DMA channel, or that use the channel of the SBWCLK pin
- speed grades that are not five ascending values
- a `BOARD_HAS_SBW` that does not match `Board::Sbw`, in both directions

### Using it in shared code

```cpp
template <typename B>
class TargetPowerT
{
	static bool SetMilliVolts(uint32_t mv)
	{
		if constexpr (B::Drive::kFitted) { /* drive */ return true; }
		else return false;
	}
};
using TargetPower = TargetPowerT<Board>;
```

## Limits

- **`if constexpr` only skips code inside a template.** In an ordinary function the discarded
  branch must still compile, so `Board::Sbw::kHz` fails when `Sbw` is `NotFitted`. Code that
  touches an optional subsystem must be a template on the board.
- **Whole source files still need `#if`.** `SbwDev.cpp` and `SbwDev.tim.cpp` are not templates.
  One macro is left, `BOARD_HAS_SBW`, tied to the struct with
  `static_assert(BOARD_HAS_SBW == Board::Sbw::kFitted)`. Drop it once the G431 has SBW wiring.
- **Code that `#if` used to remove may now be linked.** SBW alone is about 11 KB of flash and
  2 KB of RAM. The Meson build has no `--gc-sections`; adding it cut release flash from 90.9 to
  78.0 KB (BluePill) and from 82.1 to 69.2 KB (G431). That build links but has not run on
  hardware. Check what VisualGDB passes before relying on it.
- **`DEBUG`, the MCU defines and `OPT_IMPLEMENT_TEST_DB` stay macros.** They come from the build
  system or select what is included.

## Measurements

| Check | Result |
|---|---|
| `TargetPower` as macros vs. template, `-O3`, 3 boards | Identical instructions |
| Same, `-Os` | Same size and instruction counts; only function order differs |
| Generated TCLK wave vs. the 7 tables in `WaveSet.cpp` | All 7 match byte for byte |
| 7 startup modes x 3 boards today | 17 compile; 3 are rejected on purpose (G431 without SBW); 1 is broken (BluePill, timing probe) |

Baseline flash (`text`, Meson release): BluePill 90,936, G431 82,100, ST-Link V2 90,936 bytes.

Implemented result, release build, against that baseline: +40 bytes of flash and no RAM on all
three boards. The bytes are the GDB command table entry for the disabled memory map. Every
function compared in `main`, `MonitorCmd`, `TapMcu`, `GdbData`, `ChipProfile` and both transport
drivers has the same instructions as before, except for the new G431 default voltage.

`if constexpr` in an ordinary function does skip the call. The called function must be `inline`,
or it stays in the image, since the Meson build does not remove unused functions.

## Phases

Each phase is one or more commits that leave all three targets building. New or renamed files go
through the `sync-build-files` skill.

### Phase 0: safety net (done)
- Add `scripts/check_board_matrix.py`: compile every board with every startup mode, in parallel
  (the prototype takes about 8 s), and compare against the expected result.
- Record baseline sizes.

### Phase 1: remove what is not a choice (done)
- Delete `OPT_JTAG_IMPL_*`, `OPT_JTCLK_IMPL_*`, `OPT_BUFFER_LAYOUT_*`, `OPT_JTAG_SPEED_SEL_`
  and their conditionals.
- Delete `OPT_GDB_IMPL_VCP` from `platform-defs.h`, its guards in `stdproj.h` and `main.cpp`, and
  its mention in `CLAUDE.md` (Critical Constraints, item 3). The USART choices stay.
- Replace the seven `WAVESET_*` variants with one `consteval` generator taking bits per period
  and number of periods.
- Remove aliases nobody uses (`PWM_VT_3V3`, `DAC_VT_0V`, `DAC_VT_3V3`) and fix the SBW comments.
- Check `-Wundef` for firmware sources. `check_board_matrix.py` does it, because bmt and CMSIS
  headers test undefined macros on purpose and would flood an ordinary build.

### Phase 2: scalar options (done)
- Add `BoardConfig.h` with `Features`; move SWO speed, GDB options, traces and sweep parameters.
- Turn `OPT_STARTUP` into `Startup`, and its derived flags into `constexpr` functions.

### Phase 3: target voltage (pilot, done)
- Move `OPT_TARGET_HAS_*` and `kVtg*` into `Sense` and `Drive`; convert `TargetPower`.
- Set the G431 default to 3300 mV, in its own commit because it changes behavior.
- Smallest complete subsystem, with no timing risk. **Stop here and judge the result** before
  touching the transports.

### Phase 4: shared jiga header (done)
- `JigaBoard.h` holds the wiring of both BluePill targets, including the SBW pins. Their
  `platform.h` files are down to 144 (F103) and 134 (G431) lines. The release images are
  byte-identical to the ones before this phase.
- The timer channels picked for their DMA mapping stay in the targets, since the MCU decides them.
- F1/G4 differences are parameters supplied by the target, not `#ifdef` in the shared header.

### Phase 5: JTAG and SBW wiring (done)
- `Board::Jtag` and `Board::Sbw` hold the timer, SPI, DMA triggers, JTCLK wave and speed grades.
  `SpeedOf<Board::Jtag>(BusSpeed::kFast)` reads a grade; it is 0 for a transport that is not fitted.
- The direction policies are in `config/DirPolicy_BsrrMux.h` and `config/DirPolicy_FullCrh.h`.
- The generated instructions are the same as before; only the order of a few symbols changed.
- SBW on the G431 needs a `Board::Sbw` with speed grades and DMA triggers.

### Phase 6: cleanup (done)
- `platform-defs.h` and the option section of `stdproj.h` are gone. `BOARD_HAS_SBW` in
  `platform.h` replaces `OPT_SBW_IMPLEMENTATION` and `OPT_INCLUDE_SBW_TIM_`; it guards only the two
  SBW source files and the driver object. Other code uses `if constexpr (Board::Sbw::kFitted)`.
- The release images are byte-identical to the ones before this phase.
- `OPT_GEEGY_APM32F103CB` (ST-Link V2 clone pin, local to its `platform.h`) and
  `OPT_IMPLEMENT_TEST_DB` stay macros.

## Verification per phase

- Board matrix and the three release builds pass; flash and RAM stay at the baseline, or the
  difference is explained.
- Phases 3 to 5: compare the disassembly of the affected drivers. Template names change, so
  function order may differ; instructions should not.
- Phases 4 and 5: on the bench, identify a target over JTAG and SBW on ST-Link V2 and over JTAG on
  BluePill. SBW on BluePill and DTRIG on G431 are not bench-validated today, so a failure there
  does not by itself point to this refactoring.

## Target voltage on the jiga

Both BluePill targets use `kDefault_mV = 3300`, defined once in `JigaDrive`.

- The schematic ties `GEN_VT` to +3V3 through R1 (47k). `GEN_VT` then feeds the op-amp follower
  (U2) through R2 (47k) and C2 (10 uF). With no MCU pin driving the net, the target supply
  settles at 3.3 V.
- R1 only decides the level while PB9 and PA4 are both Hi-Z: in reset, or with an unprogrammed MCU.
  `AllGpioStartup` drives PB9 low, which turns the supply off until the first connect or `power`
  command.
- "Supply off" must be an actively driven low. A floating `GEN_VT` means 3.3 V **on**, so
  `JigaDrive` must not offer Hi-Z as an off state.

## GDB port

The port is a USART, `Board::kGdbUsart`. USB comes as a port type of its own when it is implemented.

## Open decisions

None.
