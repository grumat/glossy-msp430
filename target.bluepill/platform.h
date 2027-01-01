/*!
\file target.bluepill/platform.h
\brief Definitions specific for the F103 BluePill on the BluePill-G431 jiga board

This target runs the **STM32F103** daughterboard on the jiga board. The wiring is shared
with `target.bluepill.g431kb`: see Firmware.shared/config/JigaBoard.h.

F1 specifics vs the G431 target:
  - 8 MHz HSE → 72 MHz PLL; ADC prescaler /8; USB clock enabled.
  - V2REF sense is **ADC1_IN8** (PB0), not IN15 (the F103 ADC channel map differs).
  - AFIO is required (USART1 remap to PB6/PB7, TRACESWO); G4 has no AFIO.
  - DMA1 has fixed channel↔request mapping (no DMAMUX). JTMS is on TIM1_CH2 (PA9);
    the TMS-CCR-reload DMA trigger is TIM1_CH4 → DMA1_CH4, picked because SPI1_RX =
    DMA1_CH2 and SPI1_TX = DMA1_CH3 are taken (see Board::Jtag).
*/
#pragma once

using namespace Bmt;
using namespace Bmt::Gpio;

#include "platform-defs.h"
#include "config/BoardConfig.h"
#include "config/JigaBoard.h"

// Board settings (startup mode, GDB port, diagnostics) are in `struct Board` at the
// end of this file.

/// SBW (Spy-Bi-Wire) transport selection. JTAG is always compiled in; only one of
/// the two can be active at runtime (they share TIM1 + GPIO + DMA channels).
/// TapMcu::Open() picks one and calls exactly one driver's Init(), which then claims
/// every shared resource it needs. Set to OPT_SBW_IMPL_OFF to compile SBW out entirely.
/// See .claude/docs/drivers/TIM_SBW_DRIVER.md.
///
/// SBW is compiled in but UNVALIDATED on hardware. JTAG is the default transport; use
/// the `sbw_scan` monitor command to exercise SBW. The 330Ω TEST/SBWTCK handoff
/// (SbwClkToAf releasing PA0) and the buffer states need a logic-analyzer check.
#define OPT_SBW_IMPLEMENTATION		OPT_SBW_IMPL_TIM



/*!
\brief Single source of truth for which MCU peripherals this firmware owns.

`SystemInit()` calls `PeripheralEnabler::Init()` once at boot — this enables
clocks for every listed peripheral and pulses APBxRSTR / AHBRSTR for the ones
that have a reset bit. Per-class `Init()` calls are unnecessary (and deprecated).
*/
using PeripheralEnabler = Clocks::Enabler<
	// GPIO ports (PC/PD carry nothing the firmware configures)
	PortClock<Port::PA>,
	PortClock<Port::PB>,
	// AFIO — required for the USART1 PB6/PB7 remap and the SWO trace pin
	Afio,
	// DMA1 — covers all channels (CH2 SPI RX, CH3 SPI TX, CH4 TIM1_CH4 TMS reload)
	Dma::Controller<Dma::Itf::k1>,
	// Timers used by the firmware
	Timer::TimerDescriptor<Timer::kTim1>,	// DTRIG TMS (CH2 → PA9) + CC4/DMA1_CH4 reload
	Timer::TimerDescriptor<Timer::kTim4>,	// target-voltage PWM regulator (CH4 → PB9)
	// SPI1 carries JTCK/JTDO/JTDI (and the JTCLK burst) in DTRIG mode
	Spi::Hardware<Spi::Iface::k1>,
	// USART2 = GDB host serial; USART1 = target UART passthrough (VCP builds)
	UsartHardware<Usart::k2>,
	UsartHardware<Usart::k1>
>;


/// Crystal on external clock for this project
using HSE = Clocks::AnyHse<8000000UL>;
/// 72 MHz is Max freq
using PLL = Clocks::AnyPll<HSE, 72000000UL>;
/// Set the clock tree
using SysClk = Clocks::AnySycClk<
	PLL
	, Clocks::AhbPrscl::k1
	, Clocks::ApbPrscl::k2
	, Clocks::ApbPrscl::k1
	, Clocks::AdcPrscl::k8
	, Clocks::SysClkOpts::kUsbClock
	>;


using TickTimer = Timer::SysTickCounter<SysClk>;


/// Settings of this board; see Firmware.shared/config/BoardConfig.h
struct Board
{
	static constexpr Usart kGdbUsart = kJigaGdbUsart;

	static constexpr Features kFeatures{
		.startup = Startup::kGdb,
		.swo_Hz = 1125000,
	};

	/// JTAG wiring
	struct Jtag : JigaJtag
	{
		static constexpr uint32_t kSpeeds_Hz[] = { 562500, 1125000, 2250000, 4500000, 9000000 };
		/// On the F1 the channel↔DMA map is fixed: CH4 → DMA1_CH4 is free, while SPI1_RX
		/// uses DMA1_CH2 (also CH1) and SPI1_TX uses DMA1_CH3 (also CH2).
		static constexpr Timer::Channel kTmsReload = Timer::Channel::k4;
		static constexpr unsigned kTclkBitsPerPeriod = 10;
		static constexpr unsigned kTclkPeriods = 4;
		/// JTCLK = 4.5 MHz / 10 = 450 kHz
		static constexpr uint32_t kTclkSpi_Hz = 4500000;
	};

	/* SBW wiring. The compare->DMA->GPIO latency limits the top speed (see
	// SBW_SPEED_TIMING_MODEL.md in .claude/docs/drivers). The slowest grade stays above
	// ~275 kHz because the flash timing generator needs 257-476 kHz. Integer prescalers
	// round the frequencies. */
	struct Sbw : JigaSbw
	{
		/// 1.3 MHz is for good/short cabling only
		static constexpr uint32_t kSpeeds_Hz[] = { 300000, 600000, 900000, 1100000, 1300000 };
		static constexpr Timer::Channel kDataTrig = Timer::Channel::k2;		///< → DMA1_CH3
		static constexpr Timer::Channel kSampleTrig = Timer::Channel::k4;	///< → DMA1_CH4
		static constexpr Timer::Channel kDirTrig = Timer::Channel::k3;		///< unused on a buffered board
	};

	/// The timer->DMA latency probe has no resources assigned on this board
	using DmaProbe = NotFitted;

	/// V2REF (PB0) is ADC1_IN8 on the F103
	using Sense = JigaSense<8>;
	using Drive = JigaDrive<SysClk>;
};
