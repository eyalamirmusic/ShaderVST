#include "LiquidPicture.h"
#include "LiquidShading.h"

#include <ShaderVST/Render/Scene.h>

#include <algorithm>
#include <cmath>
#include <optional>
#include <span>
#include <vector>

namespace ShaderVST
{
namespace
{
using namespace eacp::GPU;

constexpr std::string_view materials[] = {"Chrome", "Glass", "Ink", "Pearl"};

constexpr auto blobs = Control::integer("blobs", "Blobs", 1, Liquid::maxBlobs, 10);
constexpr auto blobSize = Control::slider("size", "Blob Size", 0.6f, 1.5f, 1.f);
constexpr auto stickiness = Control::percent("stickiness", "Stickiness", 0.5f);
constexpr auto waves = Control::percent("waves", "Waves", 1.f, 2.f);
constexpr auto material = Control::choice("material", "Material", materials);
constexpr auto distance = Control::slider("distance", "Distance", 3.2f, 8.f, 4.4f);
constexpr auto orbit = Control::slider("orbit", "Orbit Speed", 0.f, 3.f, 0.6f);
constexpr auto quality = Control::slider("quality", "Quality", 0.4f, 1.6f, 1.2f);

constexpr Control controls[] = {
    blobs, blobSize, stickiness, waves, material, distance, orbit, quality};

constexpr auto mostRaymarchedPixels = 3.2e6f;
constexpr auto fullTurn = 6.2831853f;

struct Material
{
    float mirroring = 0.f;
    float clearness = 0.f;
    float inkiness = 0.f;
    float milkiness = 0.f;
};

constexpr Material materialLooks[] = {{.mirroring = 0.82f},
                                      {.mirroring = 0.055f, .clearness = 1.f},
                                      {.mirroring = 0.11f, .inkiness = 1.f},
                                      {.mirroring = 0.05f, .milkiness = 1.f}};

std::vector<float> getInitialMotion()
{
    constexpr auto goldenRatio = 0.6180339887;
    auto motion = std::vector<float>(Liquid::Motion::count);

    for (auto slot = Liquid::Motion::waves; slot < Liquid::Motion::count; ++slot)
    {
        auto turns = slot * goldenRatio;
        motion[static_cast<std::size_t>(slot)] =
            static_cast<float>(turns - std::floor(turns));
    }

    return motion;
}

// A ring already on its way out, so that the pool is alive from the first frame.
std::vector<float> getInitialPool()
{
    constexpr auto ringReach = 0.75f;
    constexpr auto ringWidth = 0.35f;
    constexpr auto ringWaves = 17.f;
    constexpr auto ringHeight = 0.010f;

    auto pool = std::vector<float> {};
    pool.reserve(Liquid::poolCells * Liquid::poolCells * 2);

    auto placeOf = [](int cell)
    {
        return (static_cast<float>(cell) + 0.5f) * Liquid::poolCellSize
               - Liquid::poolHalfSize;
    };

    for (auto row = 0; row < Liquid::poolCells; ++row)
    {
        for (auto column = 0; column < Liquid::poolCells; ++column)
        {
            auto away = std::hypot(placeOf(column), placeOf(row)) - ringReach;
            auto envelope =
                ringHeight * std::exp(-away * away / (ringWidth * ringWidth));
            pool.push_back(envelope * std::cos(away * ringWaves));
            pool.push_back(envelope * std::sin(away * ringWaves) * ringWaves
                           * Liquid::PoolKernel::waveSpeed);
        }
    }

    return pool;
}

struct Size
{
    int width = 0;
    int height = 0;

    bool operator==(const Size&) const = default;
};

struct LiquidScene final : Scene
{
    void prepare(Device& deviceToUse,
                 const Analyzer& analyzer,
                 const SceneTarget& targetToUse) override
    {
        device = &deviceToUse;
        target = targetToUse;

        motion = makeBuffer(getInitialMotion());
        balls = makeBuffer(std::vector<float>(Liquid::numBalls * 4));

        for (auto& pool: pools)
            pool = makeBuffer(getInitialPool());

        motionKernel.energies = analyzer.getEnergies();
        motionKernel.onsets = analyzer.getOnsets();
        motionKernel.motion = *motion;
        motionKernel.balls = *balls;
        motionKernel.prepare(deviceToUse);

        poolKernel.motion = *motion;
        poolKernel.balls = *balls;
        poolKernel.prepare(deviceToUse);

        prepareProgram(tileKernel);
        prepareProgram(marchKernel);
        prepareProgram(backgroundKernel);
        makePrograms(false);
    }

    void prepareProgram(Liquid::LiquidProgram& program) const
    {
        program.motion = *motion;
        program.balls = *balls;
        program.prepare(*device);
    }

    // Those that depend on whether there is a backdrop. resize() binds the textures.
    void makePrograms(bool withoutBackdrop)
    {
        prepareProgram(bodyKernel.emplace(withoutBackdrop));
        enlargeKernel.emplace(withoutBackdrop).prepare(*device);

        smoothing.emplace(withoutBackdrop);
        smoothing->setVertices(screenQuad);
        smoothing->prepare(target.getPipeline());

        raymarchedSize = {};
        fullSize = {};
    }

    void compute(ComputePass& pass, const SceneFrame& frame) override
    {
        if (bodyKernel->withoutBackdrop != frame.transparentBackground)
            makePrograms(frame.transparentBackground);

        followControls(frame);
        advance(pass, frame.delta);
        resize(frame);

        setCamera(tileKernel, frame);
        setCamera(marchKernel, frame);
        setShading(*bodyKernel, frame);

        pass.dispatch(tileKernel, tiles->width(), tiles->height());
        pass.barrier();
        pass.dispatch(marchKernel, hits->width(), hits->height());
        pass.barrier();
        pass.dispatch(*bodyKernel, body->width(), body->height());
        pass.barrier();

        if (!frame.transparentBackground)
        {
            setShading(backgroundKernel, frame);
            pass.dispatch(backgroundKernel, behind->width(), behind->height());
            pass.barrier();
        }

        pass.dispatch(*enlargeKernel, picture->width(), picture->height());
        pass.barrier();
    }

    void draw(RenderPass& pass, const SceneFrame& frame) override
    {
        smoothing->source = *picture;
        smoothing->texelWidth = 1.f / static_cast<float>(frame.width);
        smoothing->texelHeight = 1.f / static_cast<float>(frame.height);
        pass.draw(*smoothing);
    }

    // The knobs glide, so that blobs grow and shrink rather than pop.
    void followControls(const SceneFrame& frame)
    {
        auto& values = frame.controls;
        auto share = isFollowing ? 1.f - std::exp(frame.delta * -7.f) : 1.f;
        auto follow = [&](float& held, float target)
        { held = std::lerp(held, target, share); };

        auto& look =
            materialLooks[static_cast<std::size_t>(values.getInt(material))];
        follow(shown.mirroring, look.mirroring);
        follow(shown.clearness, look.clearness);
        follow(shown.inkiness, look.inkiness);
        follow(shown.milkiness, look.milkiness);
        follow(numBlobs, values.getFloat(blobs));
        follow(size, values.getFloat(blobSize));
        follow(blend, values.getFloat(stickiness));
        follow(waveStrength, values.getFloat(waves));
        follow(cameraDistance, values.getFloat(distance));
        isFollowing = true;

        orbitAngle = std::remainder(
            orbitAngle + frame.delta * values.getFloat(orbit) * 0.16f, fullTurn);
    }

    float getSpread() const { return 0.72f + size * 0.28f; }

    void advance(ComputePass& pass, float delta)
    {
        motionKernel.delta = delta;
        motionKernel.blobCount = numBlobs;
        motionKernel.blobSize = size;
        motionKernel.spread = getSpread();
        pass.dispatch(motionKernel, 1);
        pass.barrier();

        auto numSteps =
            static_cast<int>(std::ceil(delta / Liquid::PoolKernel::longestStep));
        poolKernel.delta = delta / static_cast<float>(std::max(numSteps, 1));

        for (auto step = 0; step < numSteps; ++step)
        {
            poolKernel.before = *pools[currentPool];
            currentPool = 1 - currentPool;
            poolKernel.after = *pools[currentPool];
            pass.dispatch(poolKernel, Liquid::poolCells, Liquid::poolCells);
            pass.barrier();
        }
    }

    void resize(const SceneFrame& frame)
    {
        auto pixels =
            static_cast<float>(frame.width) * static_cast<float>(frame.height);
        auto scale = std::min(1.f, std::sqrt(mostRaymarchedPixels / pixels))
                     * frame.controls.getFloat(quality);
        auto scaled = [&](int side)
        {
            return std::max(
                static_cast<int>(std::lround(static_cast<float>(side) * scale)), 1);
        };

        auto full = Size {frame.width, frame.height};
        auto raymarched = Size {scaled(full.width), scaled(full.height)};

        if (raymarched != raymarchedSize)
        {
            constexpr auto tile = Liquid::TileKernel::tileSize;
            tiles = makeTexture({(raymarched.width + tile - 1) / tile,
                                 (raymarched.height + tile - 1) / tile},
                                TextureFormat::RG32Float);
            hits = makeTexture(raymarched, TextureFormat::RG32Float);
            body = makeTexture(raymarched, TextureFormat::RGBA16Float);
            behind = makeTexture(raymarched, TextureFormat::RGBA16Float);

            tileKernel.target = *tiles;
            marchKernel.tiles = *tiles;
            marchKernel.target = *hits;
            bodyKernel->hits = *hits;
            bodyKernel->target = *body;
            enlargeKernel->body = *body;
            enlargeKernel->sourceWidth = static_cast<float>(raymarched.width);
            enlargeKernel->sourceHeight = static_cast<float>(raymarched.height);

            if (bodyKernel->withoutBackdrop)
            {
                bodyKernel->opacity = *behind;
                enlargeKernel->opacity = *behind;
            }
            else
            {
                backgroundKernel.body = *body;
                backgroundKernel.target = *behind;
                enlargeKernel->background = *behind;
            }
        }

        if (full != fullSize)
        {
            picture = makeTexture(full, TextureFormat::RGBA16Float);
            enlargeKernel->target = *picture;
            enlargeKernel->width = static_cast<float>(full.width);
            enlargeKernel->height = static_cast<float>(full.height);
        }

        enlargeKernel->enlargement =
            static_cast<float>(full.height) / static_cast<float>(raymarched.height);
        raymarchedSize = raymarched;
        fullSize = full;
    }

    void setCamera(Liquid::LiquidProgram& program, const SceneFrame& frame) const
    {
        constexpr auto halfViewHeight = 0.335f;
        constexpr auto narrowestHalfView = 0.40f;

        auto halfView =
            std::max(halfViewHeight, narrowestHalfView / frame.getAspect());
        auto turn = orbitAngle + getSway(frame);
        auto tilt = 0.19f + 0.045f * std::sin(frame.time * 0.083f + 1.f);
        auto numBalls = Liquid::numDrops + static_cast<int>(std::ceil(numBlobs));

        program.width = static_cast<float>(raymarchedSize.width);
        program.height = static_cast<float>(raymarchedSize.height);
        program.pixelSize = halfView / static_cast<float>(raymarchedSize.height);
        program.cameraDistance = cameraDistance;
        program.cameraTurn = {std::sin(turn), std::cos(turn)};
        program.cameraTilt = {std::sin(tilt), std::cos(tilt)};
        program.ballCount =
            static_cast<float>(std::min(numBalls, Liquid::numBalls)) + 0.25f;
        program.stickiness = 0.02f + blend * 0.76f;
        program.surfaceWaves =
            0.55f + frame.loudness.low * 0.8f + frame.loudness.mid * 0.6f;
        program.boundingRadius = getSpread() * 1.45f + size * 0.42f;
    }

    void setShading(Liquid::ShadedProgram& program, const SceneFrame& frame) const
    {
        setCamera(program, frame);

        auto colourAt = [&](float position) -> EA::Array<float, 3>
        {
            auto colour = frame.palette.getColour(position);
            return {colour.red, colour.green, colour.blue};
        };

        program.paletteColours = frame.paletteColours;
        program.pool = *pools[currentPool];
        program.firstColour = colourAt(0.f);
        program.middleColour = colourAt(0.5f);
        program.lastColour = colourAt(0.85f);
        program.studioTurn = {std::sin(orbitAngle), std::cos(orbitAngle)};
        program.waveStrength = waveStrength;
        program.mirroring = shown.mirroring;
        program.clearness = shown.clearness;
        program.inkiness = shown.inkiness;
        program.milkiness = shown.milkiness;
    }

    static float getSway(const SceneFrame& frame)
    {
        return 0.30f * std::sin(frame.time * 0.061f);
    }

    Buffer makeBuffer(const std::vector<float>& values) const
    {
        return device->makeBuffer(std::span<const float> {values},
                                  BufferUsage::Storage);
    }

    Texture makeTexture(const Size& textureSize, TextureFormat format) const
    {
        auto descriptor = TextureDescriptor {};
        descriptor.width = textureSize.width;
        descriptor.height = textureSize.height;
        descriptor.format = format;
        descriptor.computeWrite = true;
        return device->makeTexture(descriptor);
    }

    Device* device = nullptr;
    SceneTarget target;

    std::optional<Buffer> motion;
    std::optional<Buffer> balls;
    std::array<std::optional<Buffer>, 2> pools;
    std::size_t currentPool = 0;

    std::optional<Texture> tiles;
    std::optional<Texture> hits;
    std::optional<Texture> body;

    // The background, or without one how much the body hides of what is behind it.
    std::optional<Texture> behind;
    std::optional<Texture> picture;
    Size raymarchedSize;
    Size fullSize;

    Liquid::MotionKernel motionKernel;
    Liquid::PoolKernel poolKernel;
    Liquid::TileKernel tileKernel;
    Liquid::MarchKernel marchKernel;
    std::optional<Liquid::BodyKernel> bodyKernel;
    Liquid::BackgroundKernel backgroundKernel;
    std::optional<Liquid::EnlargeKernel> enlargeKernel;
    std::optional<Liquid::SmoothingShader> smoothing;

    Material shown;
    float numBlobs = 0.f;
    float size = 1.f;
    float blend = 0.f;
    float waveStrength = 0.f;
    float cameraDistance = 0.f;
    float orbitAngle = 0.f;
    bool isFollowing = false;
};
} // namespace

const SceneInfo& getLiquidScene()
{
    static constexpr auto info = SceneInfo {.id = "liquid",
                                            .name = "Liquid",
                                            .category = "3D",
                                            .controls = controls,
                                            .create = makeScene<LiquidScene>,
                                            .target = {.multisampled = false},
                                            .transparency = Transparency::Coverage};
    return info;
}

} // namespace ShaderVST
