#pragma once

#include "Analyzer.h"
#include "BandFollower.h"
#include "Loudness.h"
#include "Palette.h"
#include "Transparency.h"

#include <ShaderVST/Controls/ControlValues.h>

namespace ShaderVST
{

// What every scene draws into: linear light in RGBA16Float, cleared to black, with a
// depth buffer. The shared look (LookControls.h) and tone mapping follow.
struct SceneTarget
{
    // For ShaderProgram::prepare. Additive adds colour * alpha. Without depthTested
    // the depth buffer is neither read nor written.
    eacp::GPU::RenderPipelineDescriptor
        getPipeline(eacp::GPU::BlendMode blend = eacp::GPU::BlendMode::None,
                    bool depthTested = false) const;

    int sampleCount = 1;
};

struct SceneFrame
{
    float getAspect() const noexcept
    {
        return static_cast<float>(width) / static_cast<float>(height);
    }

    // From 0 (the lowest band) to 1 (the highest).
    float getBandLevel(float position) const noexcept
    {
        return ShaderVST::getBandLevel(bandLevels, position);
    }

    // Encoded for this frame already. Every buffer of it can be read on the GPU.
    const Analyzer& analyzer;

    // The scene's own controls.
    ControlValues controls;

    // The buffer is for a shader's getPaletteColour(): set it every frame, since it
    // changes with the palette.
    const Palette& palette;
    const eacp::GPU::Buffer& paletteColours;

    Loudness loudness;

    // On the CPU as well: BandFollower::defaultNumBands levels from 0 to 1, over the
    // analyzer's frequencies and decibels.
    std::span<const float> bandLevels = {};

    // In seconds. The delta is 0 when a frame is drawn again, and at most 0.1.
    // For a speed control, add up delta * speed: time * speed jumps as it turns.
    float time = 0.f;
    float delta = 0.f;

    // Of the target, in pixels.
    int width = 1;
    int height = 1;

    // Pixels per point, for line widths and point sizes.
    float pixelScale = 1.f;

    // Leave out the background. Never set for a scene without a Transparency.
    bool transparentBackground = false;
};

// One visualization. Message thread only. Its device and analyzer outlive it; a
// restored device gets a new scene.
class Scene
{
public:
    virtual ~Scene() = default;

    // Once, before the first frame: compile, allocate and bind.
    virtual void prepare(eacp::GPU::Device& device,
                         const Analyzer& analyzer,
                         const SceneTarget& target) = 0;

    // False while something the picture needs, such as a model, loads on another
    // thread. Drawing never waits for it. Turns true without a frame being drawn, also
    // when loading fails, and the picture fades in from then on.
    virtual bool isReady() const { return true; }

    // False while releasing the scene would wait for its loading.
    virtual bool canRelease() const { return isReady(); }

    // Before draw().
    virtual void compute(eacp::GPU::ComputePass& pass, const SceneFrame& frame);
    virtual void draw(eacp::GPU::RenderPass& pass, const SceneFrame& frame);

    // Calls compute() and draw(), each in a pass of its own, on black that is empty if
    // the background is transparent and else opaque. Override it to record the whole
    // picture into the target instead, with any passes, for example with another
    // library's renderer. No pass is open, and the target is not cleared.
    virtual void render(eacp::GPU::Frame& frame,
                        const eacp::GPU::Texture& target,
                        const SceneFrame& sceneFrame);
};

struct SceneTargetOptions
{
    // Off for a full-screen shader or a scene that smooths its own edges.
    bool multisampled = true;

    // A larger view is drawn at this many pixels and enlarged. Lower it for a shader
    // that costs a lot per pixel.
    float mostPixels = 6.0e6f;
};

struct SceneInfo
{
    // Saved in sessions: never change or reuse one.
    std::string_view id;
    std::string_view name;
    std::string_view category;

    std::span<const Control> controls;
    MakeASound::OwningPointer<Scene> (*create)();
    SceneTargetOptions target = {};
    Transparency transparency = Transparency::None;

    bool canBeTransparent() const noexcept
    {
        return transparency != Transparency::None;
    }
};

template <typename SceneType>
MakeASound::OwningPointer<Scene> makeScene()
{
    return EA::makeOwned<SceneType>();
}

} // namespace ShaderVST
