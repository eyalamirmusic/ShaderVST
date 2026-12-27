#pragma once

#include <eacp/GPU/GPU.h>

namespace ShaderVST
{

// From 0 to 1, the same for the same input.
inline eacp::GPU::Float getHash(const eacp::GPU::Float2& position)
{
    auto folded = eacp::GPU::fract(position * 0.1031f);
    auto mixed = folded.x() * (folded.y() + 33.33f) + folded.y() * 17.17f;
    return eacp::GPU::fract((folded.x() + mixed) * (folded.y() + mixed) * 91.7f);
}

inline eacp::GPU::Float getHash(const eacp::GPU::Float3& position)
{
    auto folded = eacp::GPU::fract(position * 0.1031f);
    auto shift = folded.x() * (folded.z() + 31.32f)
                 + folded.y() * (folded.y() + 31.32f)
                 + folded.z() * (folded.x() + 31.32f);
    return eacp::GPU::fract((folded.x() + folded.y() + shift * 2.f)
                            * (folded.z() + shift));
}

// Smooth value noise from 0 to 1, with features one unit wide.
inline eacp::GPU::Float getNoise(const eacp::GPU::Float2& position)
{
    auto cell = eacp::GPU::floor(position);
    auto within = position - cell;
    auto blend = within * within * (3.f - within * 2.f);

    auto cornerAt = [&](float x, float y)
    { return getHash(eacp::GPU::float2(cell.x() + x, cell.y() + y)); };

    return eacp::GPU::mix(
        eacp::GPU::mix(cornerAt(0.f, 0.f), cornerAt(1.f, 0.f), blend.x()),
        eacp::GPU::mix(cornerAt(0.f, 1.f), cornerAt(1.f, 1.f), blend.x()),
        blend.y());
}

inline eacp::GPU::Float getNoise(const eacp::GPU::Float3& position)
{
    auto cell = eacp::GPU::floor(position);
    auto within = position - cell;
    auto blend = within * within * (3.f - within * 2.f);

    auto cornerAt = [&](float x, float y, float z)
    { return getHash(eacp::GPU::float3(cell.x() + x, cell.y() + y, cell.z() + z)); };

    auto layerAt = [&](float z)
    {
        return eacp::GPU::mix(
            eacp::GPU::mix(cornerAt(0.f, 0.f, z), cornerAt(1.f, 0.f, z), blend.x()),
            eacp::GPU::mix(cornerAt(0.f, 1.f, z), cornerAt(1.f, 1.f, z), blend.x()),
            blend.y());
    };

    return eacp::GPU::mix(layerAt(0.f), layerAt(1.f), blend.z());
}

// getNoise() summed at rising frequencies, from 0 to 1, of a Float2 or a Float3. Every
// octave is written out in the shader, so keep them few inside a raymarcher.
template <typename Position>
eacp::GPU::Float getFractalNoise(const Position& position, int numOctaves)
{
    auto amplitude = 0.5f;
    auto frequency = 1.f;
    auto total = amplitude;
    auto sum = getNoise(position) * amplitude;

    for (auto octave = 1; octave < numOctaves; ++octave)
    {
        amplitude *= 0.5f;
        frequency *= 2.03f;
        total += amplitude;
        sum = sum
              + getNoise(position * frequency + static_cast<float>(octave) * 17.3f)
                    * amplitude;
    }

    return sum * (1.f / total);
}

} // namespace ShaderVST
