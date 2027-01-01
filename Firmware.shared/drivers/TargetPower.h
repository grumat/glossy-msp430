#pragma once

#include "stdproj.h"		// pulls bmt.h, which now exposes <adc.h>


/*!
Per-target target-voltage helper behind the GDB monitor "power" command (#46).

The board describes the ADC and PWM wiring in Board::Sense and Board::Drive; either
one is NotFitted when the board lacks it. This class is the shared glue:
- SENSE: ReadMilliVolts() does a single ADC conversion (e.g. the ST-Link V2 clone
  is sense-only — fixed 3.3 V supply, no controllable output).
- DRIVE: SetMilliVolts()/Off() drive the PWM_VT regulator (TIM4_CH4) where the
  board supports it (bluepill / g431). CCR maps 1:1 to millivolts; the RC filter
  ramps the rail over ~5τ. The output boots OFF.

It is a template so that code for a part that is NotFitted is not compiled.
*/
template <typename B>
class TargetPowerT
{
	using Sense = typename B::Sense;
	using Drive = typename B::Drive;

public:
	//! One-shot bring-up: sense ADC and/or the PWM_VT drive regulator (each a
	//! no-op on probes that lack it). The drive output comes up OFF (CCR=0).
	//! Call once at startup after the clock tree is configured.
	static void Init()
	{
		if constexpr (Sense::kFitted)
			Sense::AdcSetup::Init();
		if constexpr (Drive::kFitted)
		{
			Drive::PwmTimer::Setup();		// time base (PSC/ARR/CR1)
			Drive::Pwm::Setup();			// PWM1, output enabled
			Drive::Pwm::SetCompare(0);		// 0% duty → 0 V → supply off
			Drive::Pin::Setup();			// route the pin to the timer
			Drive::PwmTimer::CounterStart();
			drive_mv_ = 0;
		}
	}

	static constexpr bool HasSense() { return Sense::kFitted; }
	static constexpr bool HasDrive() { return Drive::kFitted; }

	//! Above this measured level the target is treated as externally powered, so
	//! EnsurePowered() leaves the drive off (avoids contention on a shared net).
	static constexpr uint32_t kVtgPresentThreshold = 1500;

	//! Measured target voltage in mV, or 0 if this probe cannot sense it.
	static uint32_t ReadMilliVolts()
	{
		if constexpr (Sense::kFitted)
		{
			auto *adc = Adc::Peripheral<Adc::Unit::k1>::GetDevice();
			Adc::StartConversion(adc);
			const uint32_t raw = Adc::ReadData(adc);	// 12-bit, right-aligned
			// pin = raw/4095 * VDDA; target VCC = pin * divider ratio
			return raw * Sense::kAdcRef_mV * Sense::kDivider / 4095u;
		}
		else
			return 0;
	}

	//! Drive the target supply to 'mv' (clamped to kMax_mV). Returns false on
	//! a fixed-supply probe with no controllable output. The PWM CCR equals the
	//! millivolt value 1:1; the RC filter ramps the rail over ~5τ.
	static bool SetMilliVolts(uint32_t mv)
	{
		if constexpr (Drive::kFitted)
		{
			if (mv > Drive::kMax_mV)
				mv = Drive::kMax_mV;
			Drive::Pwm::SetCompare((uint16_t)mv);
			drive_mv_ = mv;
			return true;
		}
		else
			return false;
	}

	//! Last commanded drive level in mV (0 = off / unset). 0 on sense-only probes.
	static uint32_t DriveMilliVolts()
	{
		return drive_mv_;
	}

	//! GDB "power auto" on an adjustable-supply probe: drive the rail from the
	//! sensed target voltage. Captures V2REF; a reading below kValid_mV means
	//! the target is not presenting a usable reference (invalid) and the rail
	//! falls back to kFallback_mV so the level-shifter buffers are guaranteed
	//! powered — without this the output buffers lose power and comms fail. A
	//! valid reading is copied to the output, clamped to [kMin_mV, kMax_mV].
	//! Blocks for the RC rail to settle. Returns the level driven in mV, or 0 on a
	//! probe with no controllable output.
	static uint32_t AutoPower()
	{
		if constexpr (Drive::kFitted)
		{
			uint32_t mv = Drive::kFallback_mV;		// invalid-reading fallback: full safe rail
			if constexpr (Sense::kFitted)
			{
				const uint32_t sensed = ReadMilliVolts();
				if (sensed >= Drive::kValid_mV)
				{
					mv = sensed;					// valid: copy V2REF to the output…
					if (mv < Drive::kMin_mV)
						mv = Drive::kMin_mV;		// …clamped to the buffer-safe range
					if (mv > Drive::kMax_mV)
						mv = Drive::kMax_mV;
				}
			}
			SetMilliVolts(mv);
			SettleRail(mv);
			return mv;
		}
		else
			return 0;
	}

	//! Remove the target supply (drive-capable probes only).
	static void Off()
	{
		if constexpr (Drive::kFitted)
		{
			Drive::Pwm::SetCompare(0);
			drive_mv_ = 0;
		}
	}

	//! Auto-power the target the way a TI FET does on connect: if nothing is
	//! already driving it AND it isn't externally powered, bring the supply up to
	//! kDefault_mV. Called by TapMcu::Open() so a scan powers the target
	//! without an explicit "power" command. Blocks up to ~3 s for the RC rail to
	//! settle when it actually drives (UIF likewise waits after MSP430_VCC). A
	//! no-op on sense-only / fixed-supply probes.
	static void EnsurePowered()
	{
		if constexpr (Drive::kFitted)
		{
			if (drive_mv_ != 0)
				return;					// already driving (explicit power or prior scan)
			if constexpr (Sense::kFitted)
			{
				if (ReadMilliVolts() >= kVtgPresentThreshold)
					return;				// externally powered — don't fight it
			}
			SetMilliVolts(Drive::kDefault_mV);
			SettleRail(Drive::kDefault_mV);
		}
	}

private:
	//! Block until the RC rail reaches ~90% of 'target_mv', or ~3 s timeout (so a
	//! missing/short load cannot hang the caller). No-op without voltage sense
	//! (nothing to poll). 5τ of the 47k/10µF filter is ~2.3 s, within the budget.
	static void SettleRail(uint32_t target_mv)
	{
		if constexpr (Sense::kFitted)
		{
			StopWatch sw(TickTimer::M2T<Bmt::Timer::Msec(3000)>::kTicks);
			const uint32_t ready = target_mv - target_mv / 10;	// within ~10%
			while (sw.IsNotElapsed())
			{
				if (ReadMilliVolts() >= ready)
					break;
			}
		}
	}

	static inline uint32_t drive_mv_ = 0;
};

/// Target power of the active board
using TargetPower = TargetPowerT<Board>;
