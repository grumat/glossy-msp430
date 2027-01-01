#include "stdproj.h"
#include "WaveSet.h"


/// Renders the JTCLK wave at compile time. SPI shifts the MSB first.
static consteval std::array<uint8_t, kJtclkWaveSize> MakeJtclkWave()
{
	constexpr unsigned kBits = Board::Jtag::kTclkBitsPerPeriod;
	std::array<uint8_t, kJtclkWaveSize> wave{};
	for (unsigned bit = 0; bit < kJtclkWaveSize * 8; ++bit)
	{
		if (bit % kBits >= (kBits + 1) / 2)
			wave[bit / 8] |= 0x80 >> (bit % 8);
	}
	return wave;
}


constinit const std::array<uint8_t, kJtclkWaveSize> gJtmsWave = MakeJtclkWave();
