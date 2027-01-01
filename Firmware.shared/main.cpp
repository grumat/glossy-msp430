#include "stdproj.h"
#include "ui/Gdb.h"
#include "drivers/TapMcu.h"
#include "drivers/TargetPower.h"
#include "util/ChipProfile.h"
#include "util/crc32.h"
#include "util/TimDmaTiming.h"
#include <main.inl>


/// Runs the timer→DMA latency probe with the board's Board::DmaProbe resources.
/// 1 MHz wire clock: a round number near the SBW ceiling.
template <typename P>
static inline void RunDmaProbe()
{
	using Probe = TimDmaTiming_ns::TimDmaTiming<
		SysClk, P::kTimer, P::kClkCh, P::kTrigACh, P::kTrigBCh
		, typename P::ClkPin, typename P::Dio
		, Board::kFeatures.fDmaProbeSwap ? 2 : 1, Board::kFeatures.dmaProbeMult
		, 1000000UL, P::kClkComplementary>;
	Probe::Run();
}


//! Instance of UART handler
UsartGdbDriver gUartGdb;


/// Initializes uC peripherals
extern "C" void SystemInit()
{
	/*
	** STM32F103 clones have problems with that initialization order:
	** - First initialize SWD before anything
	** - Then SWO tracing or GPIO in any desired order
	** By moving SWD initialization after GPIO, SWO will simply not work
	*/

	// One-shot peripheral clock + reset for everything this firmware uses.
	// Listed in target.*/platform.h. Replaces per-class Init()::RCC writes,
	// which are now deprecated and emit warnings if anyone still calls them.
	PeripheralEnabler::Init();

	// SWD pins
#ifdef STM32F103xB
	AfSwd3::Enable();
#endif
	// BMT initialization
	System::Init();
	// Enable peripheral clocks
	PeripheralEnabler::Reset();
	PeripheralEnabler::Enable();
	// Initializes all GPIO pins to the initial setup
	AllGpioStartup::Setup();
	// TraceSWO
	SwoTrace::Init();

	// Start clock system
	SysClk::Init();

	// Initialize delays and timers
	TickTimer::Init();
	// Serial port
	gUartGdb.Init();
	// Enable interrupts
	__enable_irq();
}


/// Main program entry
extern "C" int main()
{
	Trace() << "\n\nGlossy MSP430 " GLOSSY_FW_VERSION "\nStarting...\n";

	// Bench mode: emit the timer→DMA latency burst for the logic analyzer and halt.
	// Never returns (single-shot, like DoLogicAnalyzerTest()).
	if constexpr (Board::kFeatures.startup == Startup::kTimDmaTiming)
		RunDmaProbe<Board::DmaProbe>();

#ifdef OPT_IMPLEMENT_TEST_DB
	TestDB();
#endif

	// Indicate activity after HW initialized
	SetLedState(LedState::green);
	SetLedState(LedState::on);

	// Bring up the target-voltage sense ADC (no-op on probes without sense).
	TargetPower::Init();

	if constexpr (Board::kFeatures.IsDetectStartup())
	{
		// ── Bench detect-only mode (no GDB) ──────────────────────────────────
		// Autonomously acquire the target on the configured transport and report it
		// over SWO trace, looping so MCUs can be hot-swapped on the bench. Open()
		// already emits the identify trace + "Device:" line (+ the full memory map
		// in DEBUG builds), so no GDB host is needed to see the result.
		constexpr bool kSbw = Board::kFeatures.IsSbwStartup();
		gTapMcu.SetTransport(kSbw ? TapMcu::Transport::kSbw : TapMcu::Transport::kJtag);
		Trace() << "Bare detect mode (" << (kSbw ? "SBW" : "JTAG") << ") - no GDB\n";
		while (true)
		{
			Trace() << "\n--- scanning ---\n";
			if (gTapMcu.Open())
			{
				SetLedState(LedState::red);		// target found / attached
				gTapMcu.Close();				// release so the part can be swapped
			}
			else
			{
				SetLedState(LedState::green);	// nothing detected
				Trace() << "No target detected\n";
			}
			StopWatch().Delay<Timer::Msec(1000)>();
		}
	}
	else
	{
		Gdb gdb;
		while (true)
		{
			StopWatch().Delay<Timer::Msec(10)>();
			gdb.Serve();
		}
	}
	return 0;
}

