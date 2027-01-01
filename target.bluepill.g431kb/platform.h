/*!
\file target.bluepill.g431kb/platform.h
\brief Definitions specific for the BluePill-G431 board (STM32G431, LQFP48)

This target runs the **STM32G431** in a BluePill-size daughterboard on the jiga board. The
wiring is shared with `target.bluepill`: see Firmware.shared/config/JigaBoard.h.

⚠️  DTRIG port is NOT bench-validated on this target. Expect to re-trim
    s_cnt_offset[1..5] in JtagDev.dtrig.cpp for 160 MHz G431 timing (F1 values
    were calibrated at 72 MHz) and confirm the DMAMUX request mapping.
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
/// OFF: the G431 has no SBW speed grades and no TIM1 channels assigned to the SBW DMA yet.
#define OPT_SBW_IMPLEMENTATION			OPT_SBW_IMPL_OFF




/*!
\brief Single source of truth for which MCU peripherals this firmware owns.

`SystemInit()` calls `PeripheralEnabler::Init()` once at boot — this enables
clocks for every listed peripheral and pulses the matching reset bits. Per-class
`Init()` calls are unnecessary (and deprecated).

G4 differences vs the F1 bluepill list: there is no AFIO (per-pin AFR replaces it),
and every DMA request is routed through DMAMUX1 — so Dma::Dmamux MUST be listed.
*/
using PeripheralEnabler = Clocks::Enabler<
	// GPIO ports
	PortClock<Port::PA>,
	PortClock<Port::PB>,
	// DMA1 + DMAMUX (G4 routes every DMA request through DMAMUX1)
	Dma::Controller<Dma::Itf::k1>,
	Dma::Dmamux,
	// Timers used by the firmware
	Timer::TimerDescriptor<Timer::kTim1>,	// DTRIG TMS (CH2 → PA9) + CC3 DMA trigger
	Timer::TimerDescriptor<Timer::kTim4>,	// target-voltage PWM (CH4 → PB9)
	// SPI1 carries JTCK/JTDO/JTDI (and the JTCLK burst) in DTRIG mode
	Spi::Hardware<Spi::Iface::k1>,
	// USART2 = GDB host serial; USART1 = target UART passthrough (VCP builds)
	UsartHardware<Usart::k2>,
	UsartHardware<Usart::k1>
>;


/// HSE 8 MHz → PLL → 160 MHz SYSCLK
using HSE = Clocks::AnyHse<8000000UL>;
using PLL = Clocks::AnyPll<HSE, 160000000UL, Clocks::AutoRange1>;
using SysClk = Clocks::AnySycClk<
	PLL
	, Power::Mode::kRange1
	, Clocks::AhbPrscl::k1
	, Clocks::ApbPrscl::k2
	, Clocks::ApbPrscl::k1
	>;


/* SPI interface grades (untested on G4 — APB2 = 80 MHz at 160 MHz SYSCLK; SPI baud = APB2 / 2^N) */
static constexpr uint32_t JTCK_Speed_5 = 10000000UL;
static constexpr uint32_t JTCK_Speed_4 = 5000000UL;
static constexpr uint32_t JTCK_Speed_3 = 2500000UL;
static constexpr uint32_t JTCK_Speed_2 = 1250000UL;
static constexpr uint32_t JTCK_Speed_1 = 625000UL;


/// TIM1 channel whose compare DMA reloads the TMS CCR at the end of the entry pulse
static constexpr Timer::Channel kWaveJtagTmsRld1 = Timer::Channel::k3;


/// JTCLK wave streamed out of SPI MOSI during flash operations (util/WaveSet.h):
/// SPI bits per JTCLK period, and periods in the precomputed buffer. Their product
/// must be a multiple of 8.
static constexpr unsigned kJtclkBitsPerPeriod = 10;
static constexpr unsigned kJtclkPeriods = 4;
/// SPI clock while streaming: JTCLK = 5 MHz / 10 = 500 kHz
static constexpr uint32_t kJtclkSpiClock = 5000000UL;


using TickTimer = Timer::SysTickCounter<SysClk>;


/// Settings of this board; see Firmware.shared/config/BoardConfig.h
struct Board
{
	static constexpr Usart kGdbUsart = kJigaGdbUsart;

	static constexpr Features kFeatures{
		.startup = Startup::kGdb,
	};

	/// Resources of the timer->DMA latency probe (util/TimDmaTiming.h). The probe runs
	/// without JTAG, so it can use TIM1. Two frozen-compare triggers: CH1 -> DMA1_CH2 (A)
	/// and CH4 -> DMA1_CH4 (B). A has the lower DMA channel number, so it wins the
	/// arbitration, as on the STLinkV2.
	///
	/// PA9 and PA10 reach the connector through the DIS_* buffers, which are Hi-Z in
	/// this mode: probe the MCU pins, or pull DIS_JTAG (PB12) low to drive PA9 out.
	struct DmaProbe
	{
		static constexpr bool kFitted = true;
		/// SBWCLK PWM pin
		using ClkPin = TIM1_CH2_PA9_OUT;
		/// Pulsed data pin, idle low
		using Dio = AnyOut<Port::PA, 10, Speed::kFast, Level::kLow>;
		static constexpr Timer::Unit kTimer = Timer::kTim1;
		static constexpr Timer::Channel kClkCh = Timer::Channel::k2;
		static constexpr Timer::Channel kTrigACh = Timer::Channel::k1;
		static constexpr Timer::Channel kTrigBCh = Timer::Channel::k4;
		static constexpr bool kClkComplementary = false;
	};

	/// V2REF (PB0) is ADC1_IN15 on the G431. The ADC clock comes from the default
	/// AnyConfig (CkMode::kHclkDiv4), so the clock tree needs no ADC setting.
	using Sense = JigaSense<15>;
	using Drive = JigaDrive<SysClk>;
};
