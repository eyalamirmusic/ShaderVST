#include "MovieWriter.h"

#include "MovieFile.h"
#include "SoundPackets.h"

#include <eacp/Core/Utils/Files.h>
#include <eacp/Core/Utils/StdPath.h>
#include <eacp/Video/Demux/Mp4Demuxer.h>

#include <stdexcept>
#include <system_error>

namespace ShaderVST
{
namespace
{
constexpr auto longestWaitForEncoder = eacp::Time::MS {2};

// What an encoder counts time in, per second: other frames would be uneven.
constexpr auto timescale = 600;

// Added to every time, in seconds. eacp cuts times to whole ticks, which would put one
// that is a hair below its tick a tick too early.
constexpr auto aboveTick = 1.0e-7;

// The same for HEVC with alpha: it needs fewer for the picture, and the rest go to the
// alpha.
constexpr auto bitsPerPixel = 0.16;

[[noreturn]] void throwCannotWrite()
{
    throw std::runtime_error(
        "The movie could not be written. The disk may be full.");
}

int getBitrate(const MovieFormat& format)
{
    return static_cast<int>(bitsPerPixel * format.width * format.height
                            * format.framesPerSecond);
}

eacp::Video::VideoCodec getCodec(const MovieFormat& format)
{
    return format.transparentBackground ? eacp::Video::VideoCodec::HevcWithAlpha
                                        : eacp::Video::VideoCodec::H264;
}

void checkFormat(const MovieFormat& format)
{
    auto isEven = [](int size) { return size > 0 && size % 2 == 0; };

    if (!isEven(format.width) || !isEven(format.height))
        throw std::runtime_error("A movie's width and height must be even.");

    if (format.framesPerSecond <= 0 || timescale % format.framesPerSecond != 0)
        throw std::runtime_error("A movie cannot have "
                                 + std::to_string(format.framesPerSecond)
                                 + " frames per second.");

    if (!eacp::Video::canEncode(getCodec(format)))
        throw std::runtime_error("This system cannot write movies with a "
                                 "transparent background.");
}

void checkExtension(const eacp::FilePath& destination, const MovieFormat& format)
{
    auto extension = format.getExtension();

    if (format.transparentBackground && !destination.hasExtension(extension))
        throw std::runtime_error("A movie with a transparent background must be a "
                                 + std::string {extension} + " file.");
}
} // namespace

MovieWriter::MovieWriter(const eacp::FilePath& destinationToUse,
                         const MovieFormat& formatToUse,
                         const RecordedAudioFormat& audioToUse)
    : destination(eacp::Files::absolute(destinationToUse))
    , format(formatToUse)
    , audio(audioToUse)
    , file(destination.parentDirectory(), format.getExtension())
{
    checkFormat(format);
    checkExtension(destination, format);

    if (!eacp::Files::isDirectory(destination.parentDirectory()))
        throw std::runtime_error("The folder for the movie does not exist.");

    if (begin())
        return;

    // A sandboxed host may write only the file the user chose, and none beside it.
    file = eacp::TemporaryFile {format.getExtension()};

    if (!begin())
        throw std::runtime_error("The movie could not be started. Its folder may be "
                                 "read-only, or its size too large.");
}

bool MovieWriter::begin()
{
    auto spec = eacp::Video::EncoderSpec {};
    spec.video = {.width = format.width,
                  .height = format.height,
                  .bitrate = getBitrate(format),
                  .fps = format.framesPerSecond,
                  .codec = getCodec(format)};
    spec.audio =
        eacp::Video::AudioSpec {.sampleRate = static_cast<int>(audio.sampleRate),
                                .numChannels = audio.numChannels,
                                .bitrate = 128000 * audio.numChannels};

    encoder = eacp::Video::makeEncoder();
    return encoder->begin(file.path(), spec) && encoder->acceptsAudio();
}

// The encoder does not tell whether it is ready, only by not waiting for all this time.
bool MovieWriter::isReady()
{
    auto stopwatch = eacp::Time::Stopwatch {};
    encoder->waitUntilReady(longestWaitForEncoder);
    return stopwatch.elapsedMilliseconds()
           < static_cast<double>(longestWaitForEncoder.count);
}

bool MovieWriter::addPicture(eacp::GPU::GPUView& picture)
{
    auto scale = PerformancePicture::getPixelScale(format);
    auto seconds = format.getSeconds(numPictures) + aboveTick;

    // Before the first only, as either way draws the view.
    if (numPictures == 0)
        drawsIntoEncoder = encoder->appendNativeContent(picture, scale, seconds);
    else if (drawsIntoEncoder
             && !encoder->appendNativeContent(picture, scale, seconds))
        return false;

    if (!drawsIntoEncoder)
        encoder->appendImage(picture.renderToImage(scale), seconds);

    ++numPictures;
    return true;
}

void MovieWriter::addSound(const std::vector<std::vector<float>>& channels)
{
    waitingSound.resize(channels.size());

    for (auto index = std::size_t {0}; index < channels.size(); ++index)
        waitingSound[index].insert(waitingSound[index].end(),
                                   channels[index].begin(),
                                   channels[index].end());

    // Leaves a whole block for finish(), so that the last is not a short one.
    while (waitingSound.front().size() >= 2 * soundBlockSize)
        writeSound(soundBlockSize);
}

void MovieWriter::writeSound(int numFrames)
{
    auto pointers = std::vector<const float*> {};

    for (auto& channel: waitingSound)
        pointers.push_back(channel.data());

    auto seconds =
        static_cast<double>(numSoundFrames) / audio.sampleRate + aboveTick;
    encoder->appendAudio({pointers.data(), audio.numChannels, numFrames}, seconds);
    numSoundFrames += numFrames;

    for (auto& channel: waitingSound)
        channel.erase(channel.begin(), channel.begin() + numFrames);
}

eacp::Threads::Async<void> MovieWriter::finish()
{
    if (!waitingSound.empty() && !waitingSound.front().empty())
        writeSound(static_cast<int>(waitingSound.front().size()));

    return encoder->finish();
}

bool MovieWriter::isComplete(const eacp::FilePath& movie,
                             std::int64_t numPictures,
                             std::int64_t numSoundFrames)
{
    auto demuxer = eacp::Video::Mp4Demuxer {};

    return demuxer.open(movie) && demuxer.samples().size() == numPictures
           && demuxer.audioTrack().present
           && countSoundPackets(movie) * soundPacketSize >= numSoundFrames;
}

void MovieWriter::moveIntoPlace()
{
    if (!isComplete(file.path(), numPictures, numSoundFrames))
        throwCannotWrite();

    // Not Files::moveFile(), which may remove what is there before it fails.
    auto error = std::error_code {};
    std::filesystem::rename(
        eacp::toStdPath(file.path()), eacp::toStdPath(destination), error);

    if (error && !copyMovie(file.path(), destination))
        throwCannotWrite();
}

void MovieWriter::discard()
{
    eacp::Files::removeFile(file.path());
}

} // namespace ShaderVST
