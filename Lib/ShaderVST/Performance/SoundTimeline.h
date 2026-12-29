#pragma once

#include <cstdint>

namespace ShaderVST
{

// Finds the gaps in the sound of a recording by comparing how much there is with how
// much time has passed. Times are in seconds since the recording began.
//
// Sound may be late by up to the tolerance, as blocks never arrive evenly. More than
// that is a gap, also before the first block. The first block after a gap starts exactly when it arrived. That makes
// the next one count as late only when it is later by the tolerance than any before it,
// so uneven blocks cannot add silence again and again. A device clock that runs slow by
// 0.01 % does so every 33 minutes.
class SoundTimeline
{
public:
    static constexpr auto toleranceSeconds = 0.2;

    explicit SoundTimeline(double sampleRateToUse);

    // How many frames there are.
    std::int64_t getPosition() const noexcept { return position; }

    // How many frames of silence are due now: either a block has just arrived, or none
    // has since the last one that was added.
    std::int64_t getMissingFrames(double seconds) const noexcept;

    // The same for the end of the recording, where no tolerance applies.
    std::int64_t getMissingFramesAtEnd(double seconds) const noexcept;

    void addSilence(std::int64_t numFrames) noexcept;
    void addSound(std::int64_t numFrames) noexcept;

private:
    double sampleRate;
    std::int64_t position = 0;
    bool isInGap = false;
};

} // namespace ShaderVST
