#include "MovieSound.h"

#include <eacp/Core/ObjC/CFRef.h>
#include <eacp/Core/ObjC/Strings.h>

#import <AVFoundation/AVFoundation.h>

namespace
{
using Sample = eacp::CFRef<CMSampleBufferRef>;

struct TrackReader
{
    TrackReader(AVAsset* asset, AVMediaType type, NSDictionary* settings)
    {
        AVAssetTrack* track = [asset tracksWithMediaType:type].firstObject;

        if (track == nil)
            return;

        reader = [AVAssetReader assetReaderWithAsset:asset error:nil];
        output = [AVAssetReaderTrackOutput assetReaderTrackOutputWithTrack:track
                                                            outputSettings:settings];

        if (reader == nil || ![reader canAddOutput:output])
        {
            output = nil;
            return;
        }

        [reader addOutput:output];
        [reader startReading];
    }

    Sample next() { return {[output copyNextSampleBuffer]}; }

    AVAssetReader* reader = nil;
    AVAssetReaderTrackOutput* output = nil;
};

double getStart(const Sample& sample)
{
    return CMTimeGetSeconds(
        CMSampleBufferGetOutputPresentationTimeStamp(sample.get()));
}

void append(MovieSound& sound, const Sample& sample)
{
    auto* format = CMAudioFormatDescriptionGetStreamBasicDescription(
        CMSampleBufferGetFormatDescription(sample.get()));
    auto* block = CMSampleBufferGetDataBuffer(sample.get());

    if (format == nullptr || block == nullptr)
        return;

    auto numBytes = CMBlockBufferGetDataLength(block);
    auto samples = std::vector<float>(numBytes / sizeof(float));
    CMBlockBufferCopyDataBytes(
        block, 0, samples.size() * sizeof(float), samples.data());

    sound.sampleRate = format->mSampleRate;
    sound.numChannels = static_cast<int>(format->mChannelsPerFrame);

    for (auto n = std::size_t {0}; n < samples.size();
         n += format->mChannelsPerFrame)
        sound.samples.push_back(samples[n]);
}
} // namespace

MovieSound readMovieSound(const eacp::FilePath& path)
{
    @autoreleasepool
    {
        auto* url = [NSURL fileURLWithPath:eacp::Strings::toNSString(path.str())];
        auto* asset = [AVURLAsset assetWithURL:url];
        auto picture = TrackReader {asset, AVMediaTypeVideo, nil}.next();
        auto reader = TrackReader {asset,
                                   AVMediaTypeAudio,
                                   @{
                                       AVFormatIDKey : @(kAudioFormatLinearPCM),
                                       AVLinearPCMBitDepthKey : @32,
                                       AVLinearPCMIsFloatKey : @YES,
                                       AVLinearPCMIsBigEndianKey : @NO,
                                       AVLinearPCMIsNonInterleaved : @NO
                                   }};
        auto sample = reader.next();
        auto sound = MovieSound {};

        if (!picture || !sample)
            return sound;

        sound.startSeconds = getStart(sample) - getStart(picture);

        for (; sample; sample = reader.next())
            append(sound, sample);

        return sound;
    }
}
