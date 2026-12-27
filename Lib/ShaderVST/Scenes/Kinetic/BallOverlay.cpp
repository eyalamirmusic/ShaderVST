#include "BallOverlay.h"

#include <ShaderVST/Render/Scene.h>
#include <ShaderVST/Render/ShaderHelpers.h>

#include <algorithm>
#include <span>
#include <vector>

namespace ShaderVST::Kinetic
{
using EACPModels::Vec3;

namespace
{
using namespace eacp::GPU;

constexpr auto ballRadius = 0.15f;
constexpr auto firstBallX = -5.175f;
constexpr auto firstBallZ = 2.475f;
constexpr auto restHeight = 1.6f;

constexpr auto wireRadius = 0.0032f;
constexpr auto wireStart = ballRadius + 0.044f;
constexpr auto wireEnd = 7.3f;

struct Corner
{
    float offset[2];
};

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

struct BallInstance
{
    float centre[3];
    float cell[2];
    float metal[3];
};

struct OverlayShader : ShaderProgram
{
    Float3 getConstant(float x, float y, float z)
    {
        return float3(constant(x), constant(y), constant(z));
    }
};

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

// Multiplies what is already drawn of each sphere.
struct BallShader final : OverlayShader
{
    BallShader() { compile(); }

    void define() override
    {
        auto corner = vertexInput(&Corner::offset);
        auto place = instanceInput(&BallInstance::centre, 1);
        auto itsCell = instanceInput(&BallInstance::cell, 1);
        auto itsMetal = instanceInput(&BallInstance::metal, 1);

        auto toEye = eye - place;
        auto distanceSquared = dot(toEye, toEye);
        auto facing = toEye / sqrt(distanceSquared);
        auto right = normalize(cross(getConstant(0.f, 1.f, 0.f), facing));
        auto above = cross(facing, right);
        auto silhouette =
            sqrt(distanceSquared / (distanceSquared - ballRadius * ballRadius))
            * ballRadius * 1.08f;
        auto world = place + (right * corner.x() + above * corner.y()) * silhouette;
        setPosition(viewProjection * float4(world, 1.f));

        auto position = varying(world);
        auto centre = varying(place);
        auto cell = varying(itsCell);
        auto metal = varying(itsMetal);

        auto ray = normalize(position - eye);
        auto offset = centre - eye;
        auto along = dot(offset, ray);
        auto missSquared = max(dot(offset, offset) - along * along, 0.f);
        auto pixel = along * pixelsToUnits;
        auto coverage =
            clamp((ballRadius - sqrt(missSquared)) / pixel + 0.5f, 0.f, 1.f);
        setDiscardBelow(coverage, 0.002f);

        auto within = sqrt(max(ballRadius * ballRadius - missSquared, 0.f));
        auto hit = eye + ray * (along - within);
        auto normal = normalize(hit - centre);
        auto facingEye = clamp(dot(normal, ray) * -1.f, 0.f, 1.f);
        auto bounced = ray + normal * (facingEye * 2.f);

        auto grazing = 1.f - facingEye;
        auto edge = grazing * grazing * grazing * grazing * grazing;
        auto unchanged = getConstant(1.f, 1.f, 1.f);
        auto tint = mix(metal, unchanged, edge);
        auto seen = mix(constant(1.f), getUnblocked(hit, bounced, cell), neighbours);

        setFragment(float4(mix(unchanged, tint * seen, coverage), 1.f));
    }

    // Another sphere shows as a dark ball with a bright rim, as they all do.
    Float getUnblocked(const Float3& from, const Float3& ray, const Float2& cell)
    {
        constexpr auto reach = 2;
        auto light = constant(1.f);

        for (auto x = -reach; x <= reach; ++x)
            for (auto z = -reach; z <= reach; ++z)
            {
                if (x == 0 && z == 0)
                    continue;

                auto column = floor(cell.x() + 0.5f) + static_cast<float>(x);
                auto row = floor(cell.y() + 0.5f) + static_cast<float>(z);
                auto exists = step(0.f, column) * step(0.f, row)
                              * step(column, numColumns - 1.f)
                              * step(row, numRows - 1.f);
                auto index = clamp(
                    column * static_cast<float>(numRows) + row, 0.f, numBalls - 1.f);
                auto other = float3(column * ballSpacing + firstBallX,
                                    heights[toUInt(index)] + restHeight,
                                    row * -ballSpacing + firstBallZ);

                auto offset = other - from;
                auto along = dot(offset, ray);
                auto missSquared = dot(offset, offset) - along * along;
                auto share = missSquared / (ballRadius * ballRadius);
                auto cover = (1.f - smoothstep(0.9f, 1.05f, share))
                             * step(0.f, along) * exists;
                auto rim = share * share * share;
                light = light * mix(constant(1.f), rim * 0.75f + 0.2f, cover);
            }

        return light;
    }

    Uniform<InputBuffer> heights;
    Uniform<Float4x4> viewProjection;
    Uniform<Float3> eye;

    // The width of a pixel at a distance of 1.
    Uniform<Float> pixelsToUnits;
    Uniform<Float> neighbours;

    EACP_SHADER(heights, viewProjection, eye, pixelsToUnits, neighbours)
};

struct WireShader final : OverlayShader
{
    WireShader() { compile(); }

    void define() override
    {
        auto corner = vertexInput(&Corner::offset);
        auto place = instanceInput(&BallInstance::centre, 1);
        instanceInput(&BallInstance::cell, 1);
        instanceInput(&BallInstance::metal, 1);

        auto height = mix(place.y() + wireStart, constant(wireEnd), corner.y());
        auto point = float3(place.x(), height, place.z());
        auto toEye = eye - point;
        auto side = normalize(cross(getConstant(0.f, 1.f, 0.f), toEye));
        auto pixel = max(dot(toEye, forward) * -1.f, 0.05f) * pixelsToUnits;
        auto halfPixels = wireRadius / pixel;
        auto extent = (halfPixels + 1.f) * corner.x();
        auto world = point + side * (extent * pixel);
        setPosition(viewProjection * float4(world, 1.f));

        auto across = abs(varying(extent));
        auto radius = varying(halfPixels);
        auto position = varying(world);

        // The share of the pixel that the wire hides, however thin it is.
        auto cover =
            clamp(min(across + 0.5f, radius) - max(across - 0.5f, radius * -1.f),
                  0.f,
                  1.f);

        // Where the slot in the ceiling lets the sun in.
        constexpr auto slotLeft = -8.5f;
        constexpr auto slotRight = -7.f;
        constexpr auto slotHeight = 8.6f;
        auto fromSlot = position.x() - (slotHeight - position.y()) * 0.72f;
        auto sunny =
            smoothstep(slotLeft - 0.03f, slotLeft + 0.03f, fromSlot)
            * (1.f - smoothstep(slotRight - 0.03f, slotRight + 0.03f, fromSlot));

        auto up =
            clamp((position.y() - restHeight) / (wireEnd - restHeight), 0.f, 1.f);
        auto daylight = exp((position.x() + 8.5f) * -0.16f);
        auto steel =
            getConstant(0.80f, 0.90f, 1.f) * (daylight * (0.08f + up * 0.22f))
            + getConstant(1.f, 0.96f, 0.9f) * (0.02f + up * up * 0.05f);
        auto lit =
            steel * light + getConstant(1.f, 0.94f, 0.84f) * (sunny * sun * 0.5f);

        setFragment(float4(lit, cover * 0.85f));
    }

    Uniform<Float4x4> viewProjection;
    Uniform<Float3> eye;
    Uniform<Float3> forward;
    Uniform<Float> pixelsToUnits;
    Uniform<Float> light;
    Uniform<Float> sun;

    EACP_SHADER(viewProjection, eye, forward, pixelsToUnits, light, sun)
};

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
    struct PictureShader final : ShaderProgram
    {
        PictureShader()
        {
            picture.sampling = {TextureFilter::Linear, TextureAddressMode::Clamp};
            compile();
        }

        void define() override
        {
            auto position = vertexInput(&ScreenVertex::position);
            auto uv = varying(getTextureCoordinates(position));
            setPosition(float4(position, 0.f, 1.f));
            setFragment(float4(sample(picture, uv).xyz(), 1.f));
        }

        Uniform<Texture2D> picture;

        EACP_SHADER(picture)
    };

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
