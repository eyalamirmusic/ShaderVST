#pragma once

#include <eacp/Video/Decode/Decoder.h>
#include <eacp/Video/Decode/FrameImage.h>

namespace ShaderVST
{

struct MovieFrames
{
    int count = 0;
    int width = 0;
    int height = 0;
    eacp::Graphics::Image last;
};

inline MovieFrames decode(const eacp::FilePath& path)
{
    auto result = MovieFrames {};
    auto decoder = eacp::Video::makeDecoder();

    if (!decoder->open(path))
        return result;

    result.width = decoder->info().width;
    result.height = decoder->info().height;

    for (auto frame = eacp::Video::VideoFrame {}; decoder->nextFrame(frame);)
    {
        ++result.count;
        result.last = eacp::Video::toImage(frame);
    }

    return result;
}

} // namespace ShaderVST
