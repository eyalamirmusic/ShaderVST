#pragma once

#include <eacp/GPU/GPU.h>

// Signed distances, negative inside, from a shape centred at the origin.
namespace ShaderVST
{

inline eacp::GPU::Float getBoxDistance(const eacp::GPU::Float2& position,
                                       const eacp::GPU::Float2& halfSize,
                                       const eacp::GPU::Float& radius)
{
    auto outside = eacp::GPU::abs(position) - halfSize + radius;
    return eacp::GPU::length(eacp::GPU::max(outside, 0.f))
           + eacp::GPU::min(eacp::GPU::max(outside.x(), outside.y()), 0.f) - radius;
}

inline eacp::GPU::Float getBoxDistance(const eacp::GPU::Float3& position,
                                       const eacp::GPU::Float3& halfSize,
                                       const eacp::GPU::Float& radius)
{
    auto outside = eacp::GPU::abs(position) - halfSize + radius;
    auto largest =
        eacp::GPU::max(outside.x(), eacp::GPU::max(outside.y(), outside.z()));
    return eacp::GPU::length(eacp::GPU::max(outside, 0.f))
           + eacp::GPU::min(largest, 0.f) - radius;
}

// A circle in 2D and a sphere in 3D.
template <typename Position>
eacp::GPU::Float getBallDistance(const Position& position,
                                 const eacp::GPU::Float& radius)
{
    return eacp::GPU::length(position) - radius;
}

// Lying in the x and z plane.
inline eacp::GPU::Float getTorusDistance(const eacp::GPU::Float3& position,
                                         const eacp::GPU::Float& radius,
                                         const eacp::GPU::Float& thickness)
{
    auto across =
        eacp::GPU::length(eacp::GPU::float2(position.x(), position.z())) - radius;
    return eacp::GPU::length(eacp::GPU::float2(across, position.y())) - thickness;
}

// A line with round ends, in 2D or 3D.
template <typename Position>
eacp::GPU::Float getSegmentDistance(const Position& position,
                                    const Position& from,
                                    const Position& to,
                                    const eacp::GPU::Float& thickness)
{
    auto offset = position - from;
    auto line = to - from;
    auto along =
        eacp::GPU::clamp(eacp::GPU::dot(offset, line)
                             / eacp::GPU::max(eacp::GPU::dot(line, line), 1.0e-6f),
                         0.f,
                         1.f);
    return eacp::GPU::length(offset - line * along) - thickness;
}

// Two distances as one shape, melting together over the given width, above 0.
inline eacp::GPU::Float getSmoothUnion(const eacp::GPU::Float& first,
                                       const eacp::GPU::Float& second,
                                       const eacp::GPU::Float& width)
{
    auto near = eacp::GPU::max(width - eacp::GPU::abs(first - second), 0.f) / width;
    return eacp::GPU::min(first, second) - near * near * width * 0.25f;
}

// Counterclockwise with y up, in radians.
inline eacp::GPU::Float2 getRotated(const eacp::GPU::Float2& position,
                                    const eacp::GPU::Float& angle)
{
    auto cosine = eacp::GPU::cos(angle);
    auto sine = eacp::GPU::sin(angle);
    return eacp::GPU::float2(position.x() * cosine - position.y() * sine,
                             position.x() * sine + position.y() * cosine);
}

// How much of a pixel the shape covers, softened over the given distance on either
// side of its edge.
inline eacp::GPU::Float getCoverage(const eacp::GPU::Float& distance,
                                    const eacp::GPU::Float& softness)
{
    return 1.f - eacp::GPU::smoothstep(-softness, softness, distance);
}

} // namespace ShaderVST
