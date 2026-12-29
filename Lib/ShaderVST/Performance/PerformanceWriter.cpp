#include "PerformanceWriter.h"

#include <algorithm>
#include <stdexcept>

namespace ShaderVST
{
using namespace PerformanceFile;

namespace
{
constexpr auto fullChanges = std::size_t {1 << 16};

// Not a comparison with 0, which -0 equals too.
bool isAllZeroBits(const std::vector<float>& samples)
{
    return std::ranges::all_of(
        samples,
        [](float sample) { return std::bit_cast<std::uint32_t>(sample) == 0; });
}

std::span<const std::uint8_t> asBytes(const std::vector<float>& samples)
{
    return {reinterpret_cast<const std::uint8_t*>(samples.data()),
            samples.size() * sizeof(float)};
}
} // namespace

PerformanceWriter::PerformanceWriter(const eacp::FilePath& path, const Start& start)
    : file(path)
    , numChannels(start.format.numChannels)
{
    audio.reserve(static_cast<std::size_t>(framesPerPiece * numChannels));

    auto payload = makeStart(start);

    if (payload.size() > largestPayload)
        throw std::runtime_error("There are too many controls to record.");

    if (!write(makePrologue())
        || !write(makePiece({.type = PieceType::Start}, payload)))
        throw std::runtime_error("The recording could not be written to "
                                 + path.nativeString() + ".");
}

bool PerformanceWriter::addPreRoll(const float* const* channels, int numFrames)
{
    position = -numFrames;
    return addAudio(channels, numFrames) && writeAudio();
}

bool PerformanceWriter::addAudio(const float* const* channels, int numFrames)
{
    for (auto frame = 0; frame < numFrames && !hasFailed; ++frame)
    {
        for (auto channel = 0; channel < numChannels; ++channel)
            audio.push_back(channels[channel][frame]);

        ++position;

        if (audio.size() == static_cast<std::size_t>(framesPerPiece * numChannels))
            writeAudio();
    }

    return !hasFailed;
}

bool PerformanceWriter::addChange(const Change& change)
{
    appendChange(changes, change);
    ++numChanges;
    return changes.size() < fullChanges ? !hasFailed : writeChanges();
}

bool PerformanceWriter::finish()
{
    return writeAudio() && writeChanges()
           && write(makePiece({.type = PieceType::End, .frame = position}, {}));
}

bool PerformanceWriter::writeAudio()
{
    if (!writeChanges() || audio.empty())
        return !hasFailed;

    auto numFrames = audio.size() / static_cast<std::size_t>(numChannels);
    auto header =
        PieceHeader {.type = PieceType::Audio,
                     .frame = position - static_cast<std::int64_t>(numFrames),
                     .count = static_cast<std::uint32_t>(numFrames)};
    auto payload =
        isAllZeroBits(audio) ? std::span<const std::uint8_t> {} : asBytes(audio);
    auto isWritten = write(makePiece(header, payload));
    audio.clear();
    return isWritten;
}

bool PerformanceWriter::writeChanges()
{
    if (numChanges == 0)
        return !hasFailed;

    auto isWritten =
        write(makePiece({.type = PieceType::Changes, .count = numChanges}, changes));
    changes.clear();
    numChanges = 0;
    return isWritten;
}

bool PerformanceWriter::write(const Bytes& bytes)
{
    if (hasFailed)
        return false;

    auto span = eacp::Span {bytes.data(), static_cast<int>(bytes.size())};

    if (file.write(span) && file.flush())
    {
        numBytes += bytes.size();
        return true;
    }

    hasFailed = true;

    // Best effort: the reader also stops at a piece that is not whole.
    if (file.seek(numBytes))
        file.truncate();

    return false;
}

} // namespace ShaderVST
