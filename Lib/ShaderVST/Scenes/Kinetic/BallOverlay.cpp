#include "BallOverlay.h"
#include "BallShaders.h"

#include <ShaderVST/Render/Scene.h>

#include <algorithm>
#include <span>
#include <vector>

namespace ShaderVST::Kinetic
{
using EACPModels::Vec3;

namespace
{
constexpr Corner ballCorners[] = {{{-1.f, -1.f}},
                                  {{1.f, -1.f}},
                                  {{-1.f, 1.f}},
                                  {{-1.f, 1.f}},
                                  {{1.f, -1.f}},
                                  {{1.f, 1.f}}};

// The second is from the ball to the ceiling.
constexpr Corner wireCorners[] = {{{-1.f, 0.f}},
                                  {{1.f, 0.f}},
                                  {{-1.f, 1.f}},
                                  {{-1.f, 1.f}},
                                  {{1.f, 0.f}},
                                  {{1.f, 1.f}}};

RenderPipelineDescriptor getOverlayPipeline(const BlendState& blend,
                                            bool writesDepth)
{
    auto pipeline = RenderPipelineDescriptor {};
    pipeline.colorFormat = PixelFormat::RGBA16Float;
    pipeline.sampleCount = 1;
    pipeline.blend = blend;
    pipeline.depth = true;
    pipeline.depthWrite = writesDepth;
    pipeline.depthCompare = DepthCompare::LessEqual;
    return pipeline;
}

BlendState getMultiplyingBlend()
{
    auto blend = BlendState {};
    blend.enabled = true;
    blend.sourceColor = BlendFactor::Zero;
    blend.destinationColor = BlendFactor::SourceColor;
    blend.sourceAlpha = BlendFactor::Zero;
    blend.destinationAlpha = BlendFactor::One;
    return blend;
}

Vec3 getCentre(int column, int row, const BallHeights& heights)
{
    return {firstBallX + static_cast<float>(column) * ballSpacing,
            restHeight + heights[getBallIndex(column, row)],
            firstBallZ - static_cast<float>(row) * ballSpacing};
}

// Nearest first, so that a hidden sphere never colours the one before it.
std::vector<BallInstance> getInstances(const BallHeights& heights,
                                       const Vec3& eye,
                                       const OverlaySettings& settings)
{
    auto instances = std::vector<BallInstance> {};
    instances.reserve(numBalls);

    for (auto column = 0; column < numColumns; ++column)
    {
        const auto& metal = settings.metal[static_cast<std::size_t>(column)];

        for (auto row = 0; row < numRows; ++row)
        {
            auto centre = getCentre(column, row, heights);
            instances.push_back(
                {{centre.x, centre.y, centre.z},
                 {static_cast<float>(column), static_cast<float>(row)},
                 {metal.red, metal.green, metal.blue}});
        }
    }

    auto getDistance = [&](const BallInstance& ball)
    {
        auto offset = Vec3 {ball.centre[0], ball.centre[1], ball.centre[2]} - eye;
        return dot(offset, offset);
    };

    std::ranges::sort(instances, {}, getDistance);
    return instances;
}
} // namespace

struct BallOverlay::Shaders
{
    explicit Shaders(Device& device)
        : heights(device.makeBuffer(std::span<const float> {BallHeights {}},
                                    BufferUsage::Storage))
    {
        picture.setVertices(screenQuad);
        picture.prepare(SceneTarget {}.getPipeline());

        balls.heights = heights;
        balls.setVertices(ballCorners);
        balls.prepare(getOverlayPipeline(getMultiplyingBlend(), true));

        wires.setVertices(wireCorners);
        wires.prepare(
            getOverlayPipeline(blendStateFor(BlendMode::AlphaBlend), false));
    }

    Buffer heights;
    PictureShader picture;
    BallShader balls;
    WireShader wires;
};

BallOverlay::BallOverlay(Device& device)
    : shaders(EA::makeOwned<Shaders>(device))
{
}

BallOverlay::~BallOverlay() = default;

void BallOverlay::draw(Frame& frame,
                       const Texture& picture,
                       const Texture& target,
                       const BallHeights& heights,
                       const CameraPose& camera,
                       const OverlaySettings& settings)
{
    auto aspect =
        static_cast<float>(target.width()) / static_cast<float>(target.height());
    auto viewProjection = camera.getViewProjection(aspect);
    auto pixel = 2.f * camera.halfHeight / static_cast<float>(settings.height);
    auto instances = getInstances(heights, camera.eye, settings);

    auto& balls = shaders->balls;
    shaders->heights.update(heights.data(), sizeof(heights));
    balls.viewProjection = viewProjection;
    balls.eye = camera.eye;
    balls.pixelsToUnits = pixel;
    balls.neighbours = settings.reflectsNeighbours ? 1.f : 0.f;
    balls.setInstances(1, instances.data(), numBalls);

    auto& wires = shaders->wires;
    wires.viewProjection = viewProjection;
    wires.eye = camera.eye;
    wires.forward = camera.getForward();
    wires.pixelsToUnits = pixel;
    wires.light = settings.wireLight;
    wires.sun = settings.sunLight;
    wires.setInstances(1, instances.data(), numBalls);

    shaders->picture.picture = picture;

    auto pass = frame.beginPass(target, {.label = "Kinetic spheres"});
    pass.draw(shaders->picture);
    pass.drawInstanced(balls, numBalls);
    pass.drawInstanced(wires, numBalls);
}

} // namespace ShaderVST::Kinetic
