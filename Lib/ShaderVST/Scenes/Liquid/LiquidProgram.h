#pragma once

#include "LiquidSimulation.h"

#include <functional>

namespace ShaderVST::Liquid
{

// What the kernels that draw the scene share: the camera, the shape of the liquid and
// the pool's surface. Each declares the functions it calls first in define().
struct LiquidProgram : ComputeProgram
{
    struct View
    {
        Float3 eye;
        Float3 ray;
        Float toPool;
    };

    void reflectMembers(ShaderVisitor& visitor) override {
        EACP_GPU_FIELDS(visitor,
                        motion,
                        balls,
                        width,
                        height,
                        pixelSize,
                        cameraDistance,
                        cameraTurn,
                        cameraTilt,
                        ballCount,
                        stickiness,
                        surfaceWaves,
                        boundingRadius)}

    // The pixel's position is from the top left corner.
    View getView(const Float2& pixel)
    {
        constexpr auto cameraLift = -0.10f;

        auto across = (pixel.x() * 2.f - width) * pixelSize;
        auto up = (height * 0.9f - pixel.y() * 2.f) * pixelSize;

        auto forward = float3(cameraTurn.x() * cameraTilt.y() * -1.f,
                              cameraTilt.x() * -1.f,
                              cameraTurn.y() * cameraTilt.y() * -1.f);
        auto right = float3(cameraTurn.y(), constant(0.f), cameraTurn.x() * -1.f);
        auto above = cross(right, forward);
        auto ray = normalize(forward + right * across + above * up);
        auto eye =
            forward * -cameraDistance + float3(constant(0.f), cameraLift, 0.f);

        auto toPool = select(ray.y() < -0.0005f,
                             (poolHeight - eye.y()) / min(ray.y(), -0.0005f),
                             1000.f);

        return {eye, ray, toPool};
    }

    View getView()
    {
        auto cell = threadPosition();
        return getView(float2(toFloat(cell.x) + 0.5f, toFloat(cell.y) + 0.5f));
    }

    // How much a pixel covers at a distance of 1.
    Float getPixelAngle() { return pixelSize * 2.f; }

    Float getMotion(int slot) { return motion[static_cast<unsigned>(slot)]; }

    Float getPhase(int slot) { return getRadians(getMotion(slot)); }

    struct Wave
    {
        float x, y, z, amount;
    };

    static constexpr auto bodyWaves =
        std::array<Wave, numWaves> {{{2.9f, 1.3f, -1.9f, 0.034f},
                                     {-1.7f, 3.4f, 2.3f, 0.030f},
                                     {3.7f, -2.6f, 3.1f, 0.022f},
                                     {-4.3f, -3.1f, 2.7f, 0.017f},
                                     {5.3f, 4.1f, -3.7f, 0.0105f},
                                     {-3.9f, 6.1f, 5.7f, 0.0075f}}};

    static constexpr auto highestWave = 0.121f;

    template <std::size_t Size>
    Float getWaveAngle(const Float3& position,
                       const std::array<Wave, Size>& waves,
                       std::size_t index,
                       int firstPhase)
    {
        auto wave = waves[index];
        return position.x() * wave.x + position.y() * wave.y + position.z() * wave.z
               + getPhase(firstPhase + static_cast<int>(index));
    }

    template <std::size_t Size>
    Float3 getWaveSlope(const Float3& position,
                        const std::array<Wave, Size>& waves,
                        int firstPhase)
    {
        auto slopeAt = [&](std::size_t index)
        {
            auto wave = waves[index];
            auto slope =
                cos(getWaveAngle(position, waves, index, firstPhase)) * wave.amount;
            return getTint(slope, wave.x, wave.y, wave.z);
        };

        auto sum = slopeAt(0);

        for (auto index = std::size_t {1}; index < Size; ++index)
            sum = sum + slopeAt(index);

        return sum;
    }

    // Small balls blend over a shorter way, so that one shrinks to nothing.
    Float getBlendWidth(const Float& radius)
    {
        return stickiness * clamp(radius * 5.f, 0.f, 1.f) + 0.004f;
    }

    void declareShape()
    {
        getDistance = function<Float(Float3)>(
            "liquidDistance",
            [&](Float3 position)
            {
                auto first = balls.read4(0u);
                auto nearest = var(length(position - first.xyz()) - first.w());
                auto index = var(1u);

                auto addBall = [&]
                {
                    auto ball = var(balls.read4(index.get()));
                    auto distance =
                        length(position - ball.get().xyz()) - ball.get().w();
                    auto blend = getBlendWidth(ball.get().w());
                    auto overlap =
                        max(blend - abs(nearest.get() - distance), 0.f) / blend;
                    nearest = min(nearest.get(), distance)
                              - overlap * overlap * overlap * blend * (1.f / 6.f);
                    index += 1u;
                };

                loop(index.get() < toUInt(ballCount), addBall);

                auto skipWaves = [&]
                { returnEarly(nearest.get() - highestWave * surfaceWaves); };
                ifThen(nearest.get() > highestWave * 3.f * surfaceWaves, skipWaves);

                auto height =
                    sin(getWaveAngle(position, bodyWaves, 0, Motion::waves))
                    * bodyWaves[0].amount;

                for (auto wave = std::size_t {1}; wave < bodyWaves.size(); ++wave)
                    height =
                        height
                        + sin(getWaveAngle(position, bodyWaves, wave, Motion::waves))
                              * bodyWaves[wave].amount;

                return nearest.get() - height * surfaceWaves;
            });
    }

    // Blending the balls' directions keeps the curvature that reflections show free of
    // creases.
    void declareNormal()
    {
        getNormal = function<Float3(Float3)>(
            "liquidNormal",
            [&](Float3 position)
            {
                auto towards = [&](const Float4& ball)
                {
                    auto away = position - ball.xyz();
                    auto reach = max(length(away), 0.0001f);
                    return float4(away / reach, reach - ball.w());
                };

                auto merged = var(towards(balls.read4(0u)));
                auto index = var(1u);

                auto addBall = [&]
                {
                    auto ball = var(balls.read4(index.get()));
                    auto next = var(towards(ball.get()));
                    auto blend = getBlendWidth(ball.get().w());
                    auto difference = merged.get().w() - next.get().w();
                    auto overlap = var(max(blend - abs(difference), 0.f) / blend);
                    auto share = overlap.get() * overlap.get() * 0.5f;
                    auto distance = min(merged.get().w(), next.get().w())
                                    - share * overlap.get() * blend * (1.f / 3.f);
                    auto direction =
                        mix(merged.get().xyz(),
                            next.get().xyz(),
                            select(difference > 0.f, 1.f - share, share));
                    merged = float4(direction, distance);
                    index += 1u;
                };

                loop(index.get() < toUInt(ballCount), addBall);

                auto slope = getWaveSlope(position, bodyWaves, Motion::waves);
                return normalize(merged.get().xyz() - slope * surfaceWaves);
            });
    }

    std::function<Float(Float3)> getDistance;
    std::function<Float3(Float3)> getNormal;

    Uniform<InputBuffer> motion;
    Uniform<InputBuffer> balls;
    Uniform<Float> width;
    Uniform<Float> height;

    // Half a pixel at a distance of 1.
    Uniform<Float> pixelSize;

    Uniform<Float> cameraDistance;

    // The sine and the cosine.
    Uniform<Float2> cameraTurn;
    Uniform<Float2> cameraTilt;

    Uniform<Float> ballCount;
    Uniform<Float> stickiness;
    Uniform<Float> surfaceWaves;
    Uniform<Float> boundingRadius;
};

// One thread per tile of pixels: how far all of the tile's rays can go before they come
// near the liquid, or farAway.
struct TileKernel final : LiquidProgram
{
    static constexpr auto tileSize = 8;
    static constexpr auto farAway = 1000.f;

    TileKernel() { compile(); }

    void reflectMembers(ShaderVisitor& visitor) override
    {
        LiquidProgram::reflectMembers(visitor);
        EACP_GPU_FIELDS(visitor, target)
    }

    void define() override
    {
        constexpr auto steps = 40u;
        constexpr auto margin = 4.f;
        constexpr auto tileReach = static_cast<float>(tileSize) * 0.7072f + margin;

        declareShape();

        auto cell = threadPosition();
        auto tile = float2(toFloat(cell.x), toFloat(cell.y));
        auto view = getView((tile + 0.5f) * static_cast<float>(tileSize));
        auto spread = getPixelAngle() * tileReach;

        auto along = dot(view.eye, view.ray) * -1.f;
        auto closest = view.eye + view.ray * along;
        auto reach = boundingRadius + spread * cameraDistance;
        auto chord = reach * reach - dot(closest, closest);
        auto halfChord = sqrt(max(chord, 0.f));
        auto travelled = var(max(along - halfChord, 0.05f));
        auto end = along + halfChord;
        auto step = var(0u);

        auto march = [&]
        {
            auto away = getDistance(view.eye + view.ray * travelled.get()) * 0.88f;
            auto clear = var(away - travelled.get() * spread);
            ifThen(clear.get() < 0.004f, [&] { breakLoop(); });
            travelled += clear.get() / (1.f + spread);
            step += 1u;
        };

        ifThen(chord > 0.f,
               [&] { loop(step.get() < steps && travelled.get() < end, march); });

        auto isClear = chord <= 0.f || travelled.get() >= end;
        write(target,
              cell.x,
              cell.y,
              float4(select(isClear, farAway, travelled.get()), 0.f, 0.f, 1.f));
    }

    Uniform<WritableTexture2D> target;
};

// The distance along the ray to the liquid, then how many pixels the ray misses it by.
struct MarchKernel final : LiquidProgram
{
    MarchKernel() { compile(); }

    void reflectMembers(ShaderVisitor& visitor) override
    {
        LiquidProgram::reflectMembers(visitor);
        EACP_GPU_FIELDS(visitor, tiles, target)
    }

    void define() override
    {
        constexpr auto steps = 64u;
        constexpr auto touching = 0.06f;

        declareShape();

        auto view = getView();
        auto pixelAngle = getPixelAngle();
        auto cell = threadPosition();
        auto tile = uint2(cell.x / static_cast<unsigned>(TileKernel::tileSize),
                          cell.y / static_cast<unsigned>(TileKernel::tileSize));

        auto along = dot(view.eye, view.ray) * -1.f;
        auto end = min(along + boundingRadius, view.toPool);
        auto travelled = var(load(tiles, tile, 0u).x());
        auto nearestTravelled = var(travelled.get());
        auto nearest = var(1000.f);
        auto step = var(0u);

        auto march = [&]
        {
            auto away = var(getDistance(view.eye + view.ray * travelled.get()));
            auto missed = var(away.get() / (travelled.get() * pixelAngle));

            auto keep = [&]
            {
                nearest = missed.get();
                nearestTravelled = travelled.get();
            };

            ifThen(missed.get() < nearest.get(), keep);
            ifThen(missed.get() < touching, [&] { breakLoop(); });
            travelled +=
                max(away.get() * 0.88f, travelled.get() * pixelAngle * 0.4f);
            step += 1u;
        };

        loop(step.get() < steps && travelled.get() < end, march);

        write(target,
              cell.x,
              cell.y,
              float4(nearestTravelled.get(),
                     max(nearest.get() - touching, 0.f),
                     0.f,
                     1.f));
    }

    Uniform<Texture2D> tiles;
    Uniform<WritableTexture2D> target;
};

} // namespace ShaderVST::Liquid
