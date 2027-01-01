#pragma once

#include <iterator>		// std::size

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


/// Number of bus speed grades; the order is that of BusSpeed, slowest first
static constexpr size_t kSpeedGradeCount = 5;

/// Members of `Board::Jtag`
template <typename T>
concept JtagWiring = requires
{
	/// SPI that carries JTCK, JTDI and JTDO
	Spi::Iface{ T::kSpi };
	/// Timer that drives JTMS
	Timer::Unit{ T::kTimer };
	/// Timer channel of the JTMS pin
	Timer::Channel{ T::kTms };
	/// JTMS is on the complementary output (CHxN) of that channel
	bool{ T::kTmsComplementary };
	/// Timer channel whose compare DMA reloads the TMS CCR at the end of the entry pulse
	Timer::Channel{ T::kTmsReload };
	/// JTCK frequency of each grade, in Hz
	requires std::size(T::kSpeeds_Hz) == kSpeedGradeCount;
	/// JTCLK wave that SPI MOSI streams during flash operations (util/WaveSet.h): SPI
	/// bits per JTCLK period, and periods in the precomputed buffer
	unsigned{ T::kTclkBitsPerPeriod };
	unsigned{ T::kTclkPeriods };
	/// SPI clock while streaming that wave
	uint32_t{ T::kTclkSpi_Hz };
};

/// Members of `Board::Sbw`, unless it is NotFitted
template <typename T>
concept SbwWiring = requires
{
	requires T::kFitted;
	/// Timer that paces the SBW frames
	Timer::Unit{ T::kTimer };
	/// Timer channel of the SBWCLK pin
	Timer::Channel{ T::kClk };
	/// SBWCLK is on the complementary output (CHxN) of that channel
	bool{ T::kClkComplementary };
	/// Timer channels whose compare DMA writes the data, samples the bus and, only with
	/// kSeparateDirDma, writes the direction
	Timer::Channel{ T::kDataTrig };
	Timer::Channel{ T::kSampleTrig };
	Timer::Channel{ T::kDirTrig };
	/// true: a single data pin that changes its mode, with a DMA of its own (TimSbwSTLink);
	/// false: a buffer whose direction pin is written together with the data (TimSbw)
	bool{ T::kSeparateDirDma };
	/// How the direction changes: config/DirPolicy_*.h
	typename T::DirPolicy;
	/// SBWCLK frequency of each grade, in Hz
	requires std::size(T::kSpeeds_Hz) == kSpeedGradeCount;
};


/// Every request has a DMA channel (the Ids are bmt's Dma::AnyID types)
template <typename... Ids>
consteval bool HasDmaChannels()
{
	return ((Ids::kChan_ != Dma::Chan::kNone) && ...);
}

/// No two requests share a DMA channel
template <typename First, typename... Rest>
consteval bool AreDmaChannelsDistinct()
{
	if constexpr (sizeof...(Rest) == 0)
		return true;
	else
		return ((First::kItf_ != Rest::kItf_ || First::kChan_ != Rest::kChan_) && ...)
			&& AreDmaChannelsDistinct<Rest...>();
}

/// Each speed grade is faster than the one before
template <typename Wiring>
consteval bool AreSpeedsAscending()
{
	for (size_t i = 1; i < std::size(Wiring::kSpeeds_Hz); ++i)
		if (Wiring::kSpeeds_Hz[i] <= Wiring::kSpeeds_Hz[i - 1])
			return false;
	return Wiring::kSpeeds_Hz[0] != 0;
}


template <typename J>
consteval bool ValidateJtag()
{
	static_assert(JtagWiring<J>, "Board::Jtag is incomplete: see JtagWiring");
	if constexpr (JtagWiring<J>)
	{
		static_assert(AreSpeedsAscending<J>(), "Board::Jtag: kSpeeds_Hz must be ascending");
		static_assert(J::kTclkBitsPerPeriod * J::kTclkPeriods % 8 == 0,
			"Board::Jtag: the JTCLK wave must fill whole SPI bytes");
		static_assert(J::kTmsReload != J::kTms,
			"Board::Jtag: kTmsReload must not be the channel of the TMS pin");

		using Reload = Timer::DmaChInfo<J::kTimer, J::kTmsReload>;
		using SpiDma = Spi::DmaSpiInfo<J::kSpi>;
		static_assert(HasDmaChannels<Reload, typename SpiDma::Rx, typename SpiDma::Tx>(),
			"Board::Jtag: a DMA request has no channel on this MCU");
		static_assert(AreDmaChannelsDistinct<Reload, typename SpiDma::Rx, typename SpiDma::Tx>(),
			"Board::Jtag: kTmsReload shares a DMA channel with the SPI");
	}
	return true;
}


template <typename S>
consteval bool ValidateSbw()
{
	static_assert(SbwWiring<S>, "Board::Sbw is incomplete: see SbwWiring");
	if constexpr (SbwWiring<S>)
	{
		static_assert(AreSpeedsAscending<S>(), "Board::Sbw: kSpeeds_Hz must be ascending");

		using Data = Timer::DmaChInfo<S::kTimer, S::kDataTrig>;
		using Sample = Timer::DmaChInfo<S::kTimer, S::kSampleTrig>;
		using Dir = Timer::DmaChInfo<S::kTimer, S::kDirTrig>;
		static_assert(S::kClk != S::kDataTrig && S::kClk != S::kSampleTrig,
			"Board::Sbw: a DMA trigger uses the channel of the SBWCLK pin");
		static_assert(HasDmaChannels<Data, Sample>(),
			"Board::Sbw: a DMA request has no channel on this MCU");
		static_assert(AreDmaChannelsDistinct<Data, Sample>(),
			"Board::Sbw: kDataTrig and kSampleTrig share a DMA channel");
		if constexpr (S::kSeparateDirDma)
		{
			static_assert(S::kClk != S::kDirTrig,
				"Board::Sbw: a DMA trigger uses the channel of the SBWCLK pin");
			static_assert(HasDmaChannels<Dir>(),
				"Board::Sbw: a DMA request has no channel on this MCU");
			static_assert(AreDmaChannelsDistinct<Data, Sample, Dir>(),
				"Board::Sbw: kDirTrig shares a DMA channel");
		}
	}
	return true;
}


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
	static_assert(ValidateJtag<typename B::Jtag>());
	static_assert(!kHasSbw || B::Sbw::kFitted,
		"OPT_SBW_IMPLEMENTATION enables SBW, but Board::Sbw is NotFitted");
	if constexpr (B::Sbw::kFitted)
		static_assert(ValidateSbw<typename B::Sbw>());
	if constexpr (B::DmaProbe::kFitted)
	{
		using P = typename B::DmaProbe;
		using TrigA = Timer::DmaChInfo<P::kTimer, P::kTrigACh>;
		using TrigB = Timer::DmaChInfo<P::kTimer, P::kTrigBCh>;
		static_assert(HasDmaChannels<TrigA, TrigB>() && AreDmaChannelsDistinct<TrigA, TrigB>(),
			"Board::DmaProbe: the triggers need a DMA channel each");
	}
	static_assert(f.swo_Hz != 0, "swo_Hz must not be zero");
	static_assert(f.shortQueryReply <= 16, "the MSP430 has 16 registers");
	static_assert(f.sbwDmaLatMin_ns <= f.sbwDmaLatMax_ns, "SBW DMA latency range is reversed");

	if constexpr (B::Drive::kFitted)
	{
		using D = typename B::Drive;
		static_assert(D::PwmTimer::kTimerNum_ != B::Jtag::kTimer,
			"Board::Drive: the PWM timer is in use by JTAG");
		static_assert(D::kMin_mV <= D::kMax_mV, "Board::Drive: kMin_mV is above kMax_mV");
		static_assert(D::kDefault_mV >= D::kMin_mV && D::kDefault_mV <= D::kMax_mV,
			"Board::Drive: kDefault_mV is out of range");
		static_assert(D::kFallback_mV >= D::kMin_mV && D::kFallback_mV <= D::kMax_mV,
			"Board::Drive: kFallback_mV is out of range");
	}
	return true;
}
