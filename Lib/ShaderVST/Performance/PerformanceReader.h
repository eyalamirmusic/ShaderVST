#pragma once

#include "PerformanceFile.h"

#include <eacp/Core/Utils/File.h>
#include <eacp/Core/Utils/MemoryMappedFile.h>

#include <unordered_map>
#include <variant>

namespace ShaderVST
{

// On Windows an open eacp::File keeps the file from being renamed or deleted. A mapped
// one does not, but reading what was cut off it, or is on a lost disk, ends the process.
using PerformanceSource = std::variant<eacp::MemoryMappedFile, eacp::File>;

struct PerformanceInfo
{
    // The file's name without its extension.
    std::string getName() const { return path.stem(); }

    double getSeconds() const
    {
        return static_cast<double>(numFrames) / format.sampleRate;
    }

    eacp::FilePath path {};
    RecordedAudioFormat format {};

    // Without the pre-roll.
    std::int64_t numFrames = 0;

    // Seconds since 1970.
    std::int64_t creationTime = 0;

    // False if it is still being recorded, or its recording was cut short. All there is
    // of it can be read.
    bool isComplete = false;
};

// Throws std::runtime_error, with a message for the user, for a file that is no
// performance or is damaged. Reads only the ends of a complete one, and never the audio.
PerformanceInfo readPerformanceInfo(const eacp::FilePath& path);

// Steps through a performance. Holds its changes, but only a piece of its audio at a
// time. Frames count from where the performance begins, so the pre-roll is before 0.
// Any one thread at a time. The file may be renamed or deleted meanwhile, also on
// Windows, but nobody may make it shorter.
class PerformanceReader
{
public:
    // Throws std::runtime_error, with a message for the user, for a file that is no
    // performance or is damaged. One that was cut short ends with its last whole piece.
    explicit PerformanceReader(const eacp::FilePath& path);

    const PerformanceInfo& getInfo() const noexcept { return info; }

    // How much audio there is before frame 0.
    std::int64_t getNumPreRollFrames() const noexcept;

    std::int64_t getFrame(double seconds) const noexcept;

    // Fills one buffer per channel. Silent outside of what was recorded. Throws
    // std::runtime_error if the audio turns out to be damaged.
    void readAudio(std::int64_t frame, int numFrames, float* const* channels);

    // Every control as it was at this frame, in the order they were recorded in. Valid
    // until the next call. Fast when the frames go forward.
    const std::vector<RecordedControl>& getControls(std::int64_t frame);

    // Every text that the control has from frame 0 on, once each. Empty for a control
    // that was not recorded.
    std::vector<std::string> getTexts(std::string_view controlId) const;

private:
    struct AudioPiece
    {
        std::int64_t firstFrame;
        std::uint64_t offset;
        std::uint32_t payloadSize;
        std::uint32_t payloadCrc;
    };

    struct Change
    {
        std::int64_t frame;
        std::uint32_t control;
        float value;
        std::uint32_t text;
    };

    friend PerformanceInfo readPerformanceInfo(const eacp::FilePath& path);

    PerformanceReader(const eacp::FilePath& path, PerformanceSource source);

    bool addPiece(const PerformanceFile::PieceHeader& header, std::uint64_t offset);
    bool addAudio(const PerformanceFile::PieceHeader& header, std::uint64_t offset);
    bool addChanges(const PerformanceFile::PieceHeader& header,
                    std::uint64_t offset);
    std::uint32_t addText(const std::string& text);
    void removeDamagedEnd();
    int getNumFrames(std::size_t piece) const noexcept;
    bool loadPiece(std::size_t piece);

    PerformanceSource file;
    PerformanceInfo info;

    std::vector<AudioPiece> pieces;
    std::int64_t endFrame = 0;
    std::vector<float> loaded;
    std::optional<std::size_t> loadedPiece;

    // The texts of changes, each once, and where each is.
    std::vector<std::string> texts;
    std::unordered_map<std::string, std::uint32_t> textIndices;
    std::vector<Change> changes;

    std::vector<RecordedControl> startControls;
    std::vector<RecordedControl> controls;
    std::int64_t controlsFrame = 0;
    std::size_t numChangesDone = 0;
};

} // namespace ShaderVST
