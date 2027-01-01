#pragma once

/// SBW direction policy for boards with a buffer in the SBWDIO line: an output pin
/// selects the direction of the buffer, LOW = the probe drives, HIGH = the target drives.
/// The words are for the BSRR of the port of DirPin. TimSbw folds them into the word that
/// writes SBWDIO, so both pins have to be on the same port.
/// See "DirPolicy contract" in .claude/docs/drivers/TIM_SBW_DRIVER.md.
template <typename DirPin>
struct DirPolicy_BsrrMux
{
	static constexpr unsigned kWordsPerFlip = 1;
	static constexpr uint32_t kPortBase_ = DirPin::kPortBase_;
	static void Init() {}			///< no-op: both arrays are constexpr
	static const uint32_t* DriveOutput()
	{
		static constexpr uint32_t v[1] = { uint32_t(DirPin::kBitValue_) << 16 };	///< resets the pin
		return v;
	}
	static const uint32_t* DriveInput()
	{
		static constexpr uint32_t v[1] = { DirPin::kBitValue_ };					///< sets the pin
		return v;
	}
	static volatile uint32_t* DirRegister() { return &DirPin::Io().BSRR; }
};
