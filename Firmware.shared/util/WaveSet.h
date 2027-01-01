#pragma once

#include <array>


/// Number of bytes that hold kJtclkPeriods periods of kJtclkBitsPerPeriod SPI bits
constexpr size_t kJtclkWaveSize = kJtclkBitsPerPeriod * kJtclkPeriods / 8;
static_assert(kJtclkBitsPerPeriod * kJtclkPeriods % 8 == 0, "JTCLK wave must fill whole SPI bytes");

/// SPI bit pattern that produces the JTCLK wave on MOSI. Each period is low first,
/// then high; an odd number of bits makes the low half one bit longer.
extern const std::array<uint8_t, kJtclkWaveSize> gJtmsWave;


/// SPI device that streams gJtmsWave (JTCLK = SPI clock / kJtclkBitsPerPeriod)
using SpiJtmsWave = Spi::SpiTemplate<
	kSpiForJtag
	, SysClk
	, kJtclkSpiClock
	, Spi::Role::kMaster
	, Spi::ClkPol::kMode3
	, Spi::Bits::k8
	, Spi::Props::kDefault
	, Spi::BiDi::kFullDuplex
>;
