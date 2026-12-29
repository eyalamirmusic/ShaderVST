#include "MovieSound.h"

#include <AudioToolbox/ExtendedAudioFile.h>

MovieSound readMovieSound(const eacp::FilePath& path)
{
    auto sound = MovieSound {};
    auto name = path.str();
    auto url = CFURLCreateFromFileSystemRepresentation(
        nullptr,
        reinterpret_cast<const UInt8*>(name.data()),
        static_cast<CFIndex>(name.size()),
        false);
    auto file = ExtAudioFileRef {};
    auto error = ExtAudioFileOpenURL(url, &file);
    CFRelease(url);

    if (error != noErr)
        return sound;

    auto stored = AudioStreamBasicDescription {};
    auto size = UInt32 {sizeof(stored)};
    ExtAudioFileGetProperty(
        file, kExtAudioFileProperty_FileDataFormat, &size, &stored);

    auto wanted = AudioStreamBasicDescription {};
    wanted.mSampleRate = stored.mSampleRate;
    wanted.mFormatID = kAudioFormatLinearPCM;
    wanted.mFormatFlags = kAudioFormatFlagsNativeFloatPacked;
    wanted.mChannelsPerFrame = stored.mChannelsPerFrame;
    wanted.mBitsPerChannel = 32;
    wanted.mFramesPerPacket = 1;
    wanted.mBytesPerFrame = 4 * wanted.mChannelsPerFrame;
    wanted.mBytesPerPacket = wanted.mBytesPerFrame;
    error = ExtAudioFileSetProperty(
        file, kExtAudioFileProperty_ClientDataFormat, sizeof(wanted), &wanted);

    constexpr auto blockSize = UInt32 {1024};
    auto block = std::vector<float>(blockSize * wanted.mChannelsPerFrame);

    while (error == noErr)
    {
        auto buffers = AudioBufferList {};
        buffers.mNumberBuffers = 1;
        buffers.mBuffers[0] = {wanted.mChannelsPerFrame,
                               blockSize * wanted.mBytesPerFrame,
                               block.data()};
        auto numFrames = blockSize;
        error = ExtAudioFileRead(file, &numFrames, &buffers);

        if (error != noErr || numFrames == 0)
            break;

        for (auto n = UInt32 {0}; n < numFrames; ++n)
            sound.samples.push_back(block[n * wanted.mChannelsPerFrame]);
    }

    ExtAudioFileDispose(file);
    sound.sampleRate = wanted.mSampleRate;
    sound.numChannels = static_cast<int>(wanted.mChannelsPerFrame);
    return sound;
}
