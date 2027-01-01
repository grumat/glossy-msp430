#pragma once

#include <array>


/// Number of bytes that hold kTclkPeriods periods of kTclkBitsPerPeriod SPI bits
constexpr size_t kJtclkWaveSize = Board::Jtag::kTclkBitsPerPeriod * Board::Jtag::kTclkPeriods / 8;

/// SPI bit pattern that produces the JTCLK wave on MOSI. Each period is low first,
/// then high; an odd number of bits makes the low half one bit longer.
extern const std::array<uint8_t, kJtclkWaveSize> gJtmsWave;


/// SPI device that streams gJtmsWave (JTCLK = SPI clock / kTclkBitsPerPeriod)
using SpiJtmsWave = Spi::SpiTemplate<
	Board::Jtag::kSpi
	, SysClk
	, Board::Jtag::kTclkSpi_Hz
	, Spi::Role::kMaster
	, Spi::ClkPol::kMode3
	, Spi::Bits::k8
	, Spi::Props::kDefault
	, Spi::BiDi::kFullDuplex
>;
