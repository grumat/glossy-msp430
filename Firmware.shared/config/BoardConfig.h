#pragma once

/*
Types that a target's platform.h uses to describe its board.

Every platform.h ends with a `struct Board`. Its members are `constexpr` values
and types, so a setting that is not used costs no flash and a misspelled name is
a compile error. A subsystem that the board does not have is an alias of
`NotFitted`. ValidateBoard() rejects combinations that cannot work.

Code that depends on a setting uses `if constexpr (Board::kFeatures.xxx)`:
  - the disabled code is still compiled, so it cannot rot;
  - a function that only disabled code calls should be `inline`, otherwise it
    stays in the image (the Meson build does not remove unused functions);
  - code that uses a member missing from `NotFitted` must be in a template.
*/


/// What the firmware does at power-up
enum class Startup : uint8_t
{
	kGdb,			///< Normal mode: serve GDB over the UART
	kDetectJtag,	///< Detect targets in a loop over 4-wire JTAG, report over SWO
	kDetectSbw,		///< Detect targets in a loop over Spy-Bi-Wire, report over SWO
	kLaWaveform,	///< Emit one JTAG IR/DR/TCLK reference waveform for a logic analyzer
	kTimDmaTiming,	///< Emit the timer->DMA latency burst (util/TimDmaTiming.h)
	kSbwTdoSettle,	///< Measure the SBW TDO settle time, then halt
	kSbwLaWaveform,	///< Emit one SBW IR/DR/flash-TCLK reference waveform for a logic analyzer
};


/// Stands for a subsystem that the board does not have
struct NotFitted
{
	static constexpr bool kFitted = false;
};


/// Settings that are plain values. A board lists only what differs from the defaults.
struct Features
{
	/// Power-up behavior; all modes except kGdb are bench modes that need no GDB host
	Startup startup = Startup::kGdb;
	/// Start with the SBW transport selected; the `jtag_scan` and `sbw_scan` monitor
	/// commands change the transport at run time
	bool fDefaultSbw = false;

	/// TRACESWO bit rate
	uint32_t swo_Hz = 720000;

	/// GDB: support the multiprocess protocol extension
	bool fMultiprocess = true;
	/// GDB: offer the memory map XML
	bool fMemoryMap = false;
	/// GDB: number of registers in the '?' stop reply
	uint8_t shortQueryReply = 2;

	/// Retry a failed connect with the MagicPattern (0xA55A -> JTAG mailbox) sequence,
	/// which keeps a blank or running part halted under JTAG (issues #19/#20).
	/// UNPROVEN: no bench case has confirmed it, and its RST-low re-entry de-latches
	/// the single-pin SBW transport.
	bool fMagicPatternAcq = false;

	/// Diagnostic: trace every GDB packet over the Debug SWO channel
	bool fTraceGdbProto = false;
	/// Diagnostic: trace the matching scores while searching the chip database
	bool fDebugScoreSystem = false;
	/// Diagnostic: dump the SBW read samples (bus / clk / rd, one character per SBW
	/// cycle) over SWO on every scan. Slow; the delay can hide timing problems.
	bool fSbwDumpReadPhase = false;

	/// Measured compare->DMA->GPIO latency of the MCU; the maximum places the SBW TDO
	/// sample. Measure with Startup::kTimDmaTiming (GD32F103: 135..180 ns).
	uint16_t sbwDmaLatMin_ns = 135;
	uint16_t sbwDmaLatMax_ns = 180;

	/// kSbwTdoSettle: timer ticks per SBWCLK cycle; one step is 1 / (mult * freq)
	uint16_t sbwSettleMult = 64;
	/// kSbwTdoSettle: SBWCLK frequency; a low value gives a long low phase to sweep
	uint32_t sbwSettle_Hz = 300000;
	/// kSbwTdoSettle: reads per step
	uint16_t sbwSettleReps = 32;

	/// kSbwLaWaveform: flash TCLK pulses. 35 is a real Gen1/Gen2 word write; more than
	/// 127 also exercises the split into several bursts.
	uint32_t sbwLaFlashPulses = 35;

	/// kTimDmaTiming: timer ticks per SBWCLK cycle (even); 16 or 32 give finer steps
	uint16_t dmaProbeMult = 8;
	/// kTimDmaTiming: swap the set and reset DMA channels (the priority experiment)
	bool fDmaProbeSwap = false;

	/// The startup mode connects over SBW
	constexpr bool IsSbwStartup() const
	{
		return startup == Startup::kDetectSbw
			|| startup == Startup::kSbwTdoSettle
			|| startup == Startup::kSbwLaWaveform;
	}
	/// The startup mode connects to the target by itself, without a GDB host. The
	/// waveform and settle modes run from the driver during that connect.
	constexpr bool IsDetectStartup() const
	{
		return IsSbwStartup()
			|| startup == Startup::kDetectJtag
			|| startup == Startup::kLaWaveform;
	}
};


/// Checks the settings of a board; stdproj.h calls it for the active one.
/// kHasSbw tells if the SBW driver is compiled in.
template <typename B, bool kHasSbw>
consteval bool ValidateBoard()
{
	constexpr Features f = B::kFeatures;
	static_assert(kHasSbw || !f.IsSbwStartup(),
		"this startup mode needs SBW, but the board has no SBW driver");
	static_assert(kHasSbw || !f.fDefaultSbw,
		"fDefaultSbw needs SBW, but the board has no SBW driver");
	static_assert(f.startup != Startup::kTimDmaTiming || B::DmaProbe::kFitted,
		"Startup::kTimDmaTiming needs Board::DmaProbe");
	static_assert(f.swo_Hz != 0, "swo_Hz must not be zero");
	static_assert(f.shortQueryReply <= 16, "the MSP430 has 16 registers");
	static_assert(f.sbwDmaLatMin_ns <= f.sbwDmaLatMax_ns, "SBW DMA latency range is reversed");

	if constexpr (B::Drive::kFitted)
	{
		using D = typename B::Drive;
		static_assert(D::kMin_mV <= D::kMax_mV, "Board::Drive: kMin_mV is above kMax_mV");
		static_assert(D::kDefault_mV >= D::kMin_mV && D::kDefault_mV <= D::kMax_mV,
			"Board::Drive: kDefault_mV is out of range");
		static_assert(D::kFallback_mV >= D::kMin_mV && D::kFallback_mV <= D::kMax_mV,
			"Board::Drive: kFallback_mV is out of range");
	}
	return true;
}
