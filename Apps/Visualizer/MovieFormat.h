#pragma once

#include <cstdint>
#include <string_view>

namespace ShaderVST
{

// The settings of an export. A finished movie remembers all of them, and is used again
// only for the same ones: MovieFolder.cpp saves every member.
struct MovieFormat
{
    double getSeconds(std::int64_t frame) const
    {
        return static_cast<double>(frame) / framesPerSecond;
    }

    // Of its file: ".mp4", or ".mov" for a transparent one.
    std::string_view getExtension() const
    {
        return transparentBackground ? ".mov" : ".mp4";
    }

    bool operator==(const MovieFormat& other) const = default;

    // In pixels.
    int width = 1920;
    int height = 1080;

    int framesPerSecond = 60;

    // Of the scenes that can be without one. The others fill the picture as usual.
    bool transparentBackground = false;
};

} // namespace ShaderVST
