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
    DMA1_CH2 and SPI1_TX = DMA1_CH3 are taken (see kWaveJtagTmsRld1).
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


/* SPI interface grades — used by both SPI and DTRIG modes */
/// Constant for 9 MHz communication grade
static constexpr uint32_t JTCK_Speed_5 = 9000000UL;
/// Constant for 4.5 MHz communication grade
static constexpr uint32_t JTCK_Speed_4 = 4500000UL;
/// Constant for 2.25 MHz communication grade
static constexpr uint32_t JTCK_Speed_3 = 2250000UL;
/// Constant for 1.125 MHz communication grade
static constexpr uint32_t JTCK_Speed_2 = 1125000UL;
/// Constant for 0.563 MHz communication grade
static constexpr uint32_t JTCK_Speed_1 = 562500UL;

/* SBW wire-rate grades. Floor is the flash timing generator (f_FTG must stay in
// 257-476 kHz), so the slowest grade can't drop below ~275 kHz. Values mirror
// target.stlinv2 — fine-tune per board at the bench. */
static constexpr uint32_t SBW_Speed_5 = 1300000UL;	///< top — good/short cabling only
static constexpr uint32_t SBW_Speed_4 = 1100000UL;	///< safe default top speed
static constexpr uint32_t SBW_Speed_3 = 900000UL;
static constexpr uint32_t SBW_Speed_2 = 600000UL;
static constexpr uint32_t SBW_Speed_1 = 300000UL;	///< slowest: can't go below 275 kHz (min flash clock)


/// TIM1 channel whose compare DMA reloads the TMS CCR at the end of the entry pulse.
/// On the F1 the channel↔DMA map is fixed: CH4 → DMA1_CH4 is free, while SPI1_RX uses
/// DMA1_CH2 (also CH1) and SPI1_TX uses DMA1_CH3 (also CH2).
static constexpr Timer::Channel kWaveJtagTmsRld1 = Timer::Channel::k4;

/* TIM1 channels that trigger the SBW DMA. They reuse the DMA channels of JTAG, which
// never runs together with SBW. */
static constexpr Timer::Channel kWaveSbwDataTrig     = Timer::Channel::k2;	///< → DMA1_CH3 (composite data|dir BSRR)
static constexpr Timer::Channel kWaveSbwSampleTrig   = Timer::Channel::k4;	///< → DMA1_CH4 (IDR sample)
static constexpr Timer::Channel kWaveSbwDirTrig      = Timer::Channel::k3;	///< unused on a buffered board


/// JTCLK wave streamed out of SPI MOSI during flash operations (util/WaveSet.h):
/// SPI bits per JTCLK period, and periods in the precomputed buffer. Their product
/// must be a multiple of 8.
static constexpr unsigned kJtclkBitsPerPeriod = 10;
static constexpr unsigned kJtclkPeriods = 4;
/// SPI clock while streaming: JTCLK = 4.5 MHz / 10 = 450 kHz
static constexpr uint32_t kJtclkSpiClock = 4500000UL;


using TickTimer = Timer::SysTickCounter<SysClk>;


/// Settings of this board; see Firmware.shared/config/BoardConfig.h
struct Board
{
	static constexpr Usart kGdbUsart = kJigaGdbUsart;

	static constexpr Features kFeatures{
		.startup = Startup::kGdb,
		.swo_Hz = 1125000,
	};

	/// The timer->DMA latency probe has no resources assigned on this board
	using DmaProbe = NotFitted;

	/// V2REF (PB0) is ADC1_IN8 on the F103
	using Sense = JigaSense<8>;
	using Drive = JigaDrive<SysClk>;
};
