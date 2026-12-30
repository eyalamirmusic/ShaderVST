#include "PerformanceReader.h"

#include <eacp/Core/Utils/File.h>

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace ShaderVST
{
using namespace PerformanceFile;

namespace
{
constexpr auto longestPreRoll = std::int64_t {1} << 26;

struct Opening
{
    Start start;
    std::uint64_t firstPiece = 0;
    std::uint64_t fileSize = 0;

    // The length by the last piece, of a complete file.
    std::optional<std::int64_t> numFrames {};
};

[[noreturn]] void throwDamaged(const eacp::FilePath& path)
{
    throw std::runtime_error("The recording \"" + path.stem() + "\" is damaged.");
}

[[noreturn]] void throwCannotOpen(const eacp::FilePath& path)
{
    throw std::runtime_error("The recording \"" + path.stem()
                             + "\" could not be opened.");
}

// Each fills all of the bytes, or returns false.
bool fill(eacp::File& file, std::uint64_t offset, std::span<std::uint8_t> bytes)
{
    auto size = static_cast<int>(bytes.size());
    return file.read(offset, {bytes.data(), size}) == size;
}

bool fill(const eacp::MemoryMappedFile& file,
          std::uint64_t offset,
          std::span<std::uint8_t> bytes)
{
    if (offset > file.size() || bytes.size() > file.size() - offset)
        return false;

    std::copy_n(file.bytes().data() + offset, bytes.size(), bytes.data());
    return true;
}

bool fill(PerformanceSource& source,
          std::uint64_t offset,
          std::span<std::uint8_t> bytes)
{
    return std::visit([&](auto& file) { return fill(file, offset, bytes); }, source);
}

// Empty if there are fewer. Callers limit the size.
std::optional<Bytes> readBytes(auto& file, std::uint64_t offset, std::uint32_t size)
{
    auto bytes = Bytes(size);
    return fill(file, offset, bytes) ? std::optional {std::move(bytes)}
                                     : std::nullopt;
}

PerformanceSource mapFile(const eacp::FilePath& path)
{
    auto file = eacp::MemoryMappedFile {path};

    if (!file.isValid())
        throwCannotOpen(path);

    return file;
}

std::optional<PieceHeader> readHeader(auto& file, std::uint64_t offset)
{
    auto bytes = readBytes(file, offset, headerSize);
    return bytes ? parseHeader(*bytes) : std::nullopt;
}

std::optional<Bytes>
    readPayload(auto& file, const PieceHeader& header, std::uint64_t offset)
{
    if (header.payloadSize > largestPayload)
        return {};

    auto bytes = readBytes(file, offset, header.payloadSize);
    return bytes && getCrc(*bytes) == header.payloadCrc ? bytes : std::nullopt;
}

void checkPrologue(eacp::File& file)
{
    auto bytes = readBytes(file, 0, prologueSize);

    if (!bytes || !std::equal(signature.begin(), signature.end(), bytes->begin()))
        throw std::runtime_error("\"" + file.path().fileName()
                                 + "\" is not a ShaderVST recording.");

    auto fileVersion = std::uint32_t {};
    std::memcpy(&fileVersion, bytes->data() + signature.size(), sizeof(fileVersion));

    if (fileVersion > version)
        throw std::runtime_error("The recording \"" + file.path().stem()
                                 + "\" was made by a newer version of ShaderVST.");

    if (fileVersion != version)
        throwDamaged(file.path());
}

std::optional<std::int64_t> readEnd(eacp::File& file, const Opening& opening)
{
    if (opening.fileSize < opening.firstPiece + headerSize)
        return {};

    auto header = readHeader(file, opening.fileSize - headerSize);
    auto mostFrames = static_cast<std::int64_t>(opening.fileSize / headerSize
                                                * mostFramesPerPiece);

    if (!header || header->type != PieceType::End || header->payloadSize != 0
        || header->frame < 0 || header->frame > mostFrames)
        return {};

    return header->frame;
}

Opening open(eacp::File& file)
{
    if (!file.isRegularFile() || !file.openForRead())
        throwCannotOpen(file.path());

    checkPrologue(file);

    auto header = readHeader(file, prologueSize);

    if (!header || header->type != PieceType::Start)
        throwDamaged(file.path());

    auto payload = readPayload(file, *header, prologueSize + headerSize);
    auto start = payload ? parseStart(*payload) : std::nullopt;

    if (!start)
        throwDamaged(file.path());

    auto opening = Opening {.start = std::move(*start),
                            .firstPiece = prologueSize + headerSize
                                          + std::uint64_t {header->payloadSize},
                            .fileSize = file.size()};
    opening.numFrames = readEnd(file, opening);
    return opening;
}

Opening open(const eacp::FilePath& path)
{
    auto file = eacp::File {path};
    return open(file);
}

PerformanceInfo makeInfo(const eacp::FilePath& path, const Opening& opening)
{
    return {.path = path,
            .format = opening.start.format,
            .numFrames = opening.numFrames.value_or(0),
            .creationTime = opening.start.creationTime,
            .isComplete = opening.numFrames.has_value()};
}
} // namespace

PerformanceInfo readPerformanceInfo(const eacp::FilePath& path)
{
    auto opening = open(path);

    if (opening.numFrames)
        return makeInfo(path, opening);

    // Not mapped: whoever records it makes it shorter when the disk is full.
    return PerformanceReader {path, eacp::File {path}}.getInfo();
}

PerformanceReader::PerformanceReader(const eacp::FilePath& path)
    : PerformanceReader(path, mapFile(path))
{
}

PerformanceReader::PerformanceReader(const eacp::FilePath& path,
                                     PerformanceSource source)
    : file(std::move(source))
{
    auto opening = open(path);
    info = makeInfo(path, opening);
    startControls = std::move(opening.start.controls);
    controls = startControls;

    auto offset = opening.firstPiece;

    while (offset < opening.fileSize)
    {
        auto header = readHeader(file, offset);
        auto payload = offset + headerSize;
        auto isWhole = header && payload + header->payloadSize <= opening.fileSize;

        // Where a recording was cut short, anything may follow its last whole piece.
        if (!isWhole || !addPiece(*header, payload))
        {
            if (info.isComplete)
                throwDamaged(path);

            break;
        }

        offset = payload + header->payloadSize;

        if (header->type == PieceType::End && offset != opening.fileSize)
            throwDamaged(path);
    }

    if (info.isComplete)
        return;

    removeDamagedEnd();
    info.numFrames = std::max<std::int64_t>(endFrame, 0);
}

std::int64_t PerformanceReader::getNumPreRollFrames() const noexcept
{
    return pieces.empty() ? 0 : -pieces.front().firstFrame;
}

std::int64_t PerformanceReader::getFrame(double seconds) const noexcept
{
    return std::llround(seconds * info.format.sampleRate);
}

void PerformanceReader::readAudio(std::int64_t frame,
                                  int numFrames,
                                  float* const* channels)
{
    auto numChannels = static_cast<std::size_t>(info.format.numChannels);

    for (auto channel = std::size_t {0}; channel < numChannels; ++channel)
        std::fill_n(channels[channel], std::max(numFrames, 0), 0.f);

    if (pieces.empty() || numFrames <= 0 || frame >= endFrame
        || frame <= pieces.front().firstFrame - numFrames)
        return;

    auto start = std::max(frame, pieces.front().firstFrame);
    auto end = std::min(frame + numFrames, endFrame);
    auto next = std::ranges::upper_bound(pieces, start, {}, &AudioPiece::firstFrame);
    auto piece = static_cast<std::size_t>(next - pieces.begin()) - 1;

    for (; start < end; ++piece)
    {
        if (!loadPiece(piece))
            throwDamaged(info.path);

        auto pieceStart = pieces[piece].firstFrame;
        auto pieceEnd = std::min(pieceStart + getNumFrames(piece), end);

        for (; start < pieceEnd; ++start)
        {
            auto from = static_cast<std::size_t>(start - pieceStart) * numChannels;

            for (auto channel = std::size_t {0}; channel < numChannels; ++channel)
                channels[channel][start - frame] = loaded[from + channel];
        }
    }
}

const std::vector<RecordedControl>&
    PerformanceReader::getControls(std::int64_t frame)
{
    if (frame < controlsFrame)
    {
        controls = startControls;
        numChangesDone = 0;
    }

    controlsFrame = frame;

    for (; numChangesDone < changes.size(); ++numChangesDone)
    {
        auto& change = changes[numChangesDone];

        if (change.frame > frame)
            break;

        auto& control = controls[change.control];
        control.value = change.value;
        control.text = texts[change.text];
    }

    return controls;
}

std::vector<std::string>
    PerformanceReader::getTexts(std::string_view controlId) const
{
    auto control = std::ranges::find(startControls, controlId, &RecordedControl::id);

    if (control == startControls.end())
        return {};

    auto index = static_cast<std::uint32_t>(control - startControls.begin());
    auto found = std::vector<std::string> {control->text};

    for (auto& change: changes)
    {
        if (change.control != index)
            continue;

        if (change.frame == 0)
            found.clear();

        auto& text = texts[change.text];

        if (std::ranges::find(found, text) == found.end())
            found.push_back(text);
    }

    return found;
}

// False if damaged.
bool PerformanceReader::addPiece(const PieceHeader& header, std::uint64_t offset)
{
    switch (header.type)
    {
        case PieceType::Start:
            return false;
        case PieceType::Audio:
            return addAudio(header, offset);
        case PieceType::Changes:
            return addChanges(header, offset);
        case PieceType::End:
            return header.payloadSize == 0 && header.frame == endFrame;
    }

    return true;
}

bool PerformanceReader::addAudio(const PieceHeader& header, std::uint64_t offset)
{
    auto isExpected = pieces.empty()
                          ? header.frame <= 0 && header.frame >= -longestPreRoll
                          : header.frame == endFrame;
    auto fullSize = std::uint64_t {header.count} * sizeof(float)
                    * static_cast<std::uint64_t>(info.format.numChannels);

    if (!isExpected || header.count == 0 || header.count > mostFramesPerPiece
        || (header.payloadSize != 0 && header.payloadSize != fullSize))
        return false;

    pieces.push_back({header.frame, offset, header.payloadSize, header.payloadCrc});
    endFrame = header.frame + header.count;
    return true;
}

bool PerformanceReader::addChanges(const PieceHeader& header, std::uint64_t offset)
{
    auto payload = readPayload(file, header, offset);

    if (!payload)
        return false;

    auto rest = std::span<const std::uint8_t> {*payload};
    auto numBefore = changes.size();
    auto lastFrame = changes.empty() ? 0 : changes.back().frame;

    for (auto n = std::uint32_t {0}; n < header.count; ++n)
    {
        auto change = takeChange(rest);

        if (!change || change->frame < lastFrame
            || change->control >= startControls.size())
        {
            changes.resize(numBefore);
            return false;
        }

        lastFrame = change->frame;
        changes.push_back(
            {change->frame, change->control, change->value, addText(change->text)});
    }

    return true;
}

std::uint32_t PerformanceReader::addText(const std::string& text)
{
    auto [found, isNew] =
        textIndices.try_emplace(text, static_cast<std::uint32_t>(texts.size()));

    if (isNew)
        texts.push_back(text);

    return found->second;
}

// A computer that went down may have made the file longer before it filled it.
void PerformanceReader::removeDamagedEnd()
{
    while (!pieces.empty() && !loadPiece(pieces.size() - 1))
    {
        endFrame = pieces.back().firstFrame;
        pieces.pop_back();
    }
}

int PerformanceReader::getNumFrames(std::size_t piece) const noexcept
{
    auto end = piece + 1 < pieces.size() ? pieces[piece + 1].firstFrame : endFrame;
    return static_cast<int>(end - pieces[piece].firstFrame);
}

// False if damaged.
bool PerformanceReader::loadPiece(std::size_t piece)
{
    if (loadedPiece == piece)
        return true;

    loadedPiece.reset();

    auto& [firstFrame, offset, payloadSize, payloadCrc] = pieces[piece];
    auto numSamples = static_cast<std::size_t>(getNumFrames(piece))
                      * static_cast<std::size_t>(info.format.numChannels);
    loaded.assign(numSamples, 0.f);

    if (payloadSize > 0)
    {
        auto bytes = std::span {reinterpret_cast<std::uint8_t*>(loaded.data()),
                                std::size_t {payloadSize}};

        if (!fill(file, offset, bytes) || getCrc(bytes) != payloadCrc)
            return false;
    }

    loadedPiece = piece;
    return true;
}

} // namespace ShaderVST
