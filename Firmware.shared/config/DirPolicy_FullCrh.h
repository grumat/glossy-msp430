#pragma once

/// SBW direction policy for boards with a single SBWDIO pin, which changes between output
/// and floating input. A DMA writes the whole mode register of pins 8 to 15 (CRH, so this
/// is for the STM32F1 only) per direction change, hence all these pins belong to the SBW
/// driver. Both pin groups give a constexpr CRH word.
/// See "DirPolicy contract" in .claude/docs/drivers/TIM_SBW_DRIVER.md.
template <typename DriveGroup, typename ReleaseGroup>
struct DirPolicy_FullCrh
{
	static constexpr unsigned kWordsPerFlip = 1;
	static void Init() {}			///< no-op: both arrays are constexpr
	static const uint32_t* DriveOutput()
	{
		static constexpr uint32_t v[1] = { DriveGroup::kCRH_ };
		return v;
	}
	static const uint32_t* DriveInput()
	{
		static constexpr uint32_t v[1] = { ReleaseGroup::kCRH_ };
		return v;
	}
	static volatile uint32_t* DirRegister() { return &DriveGroup::Io().CRH; }
};
