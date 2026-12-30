#pragma once

#include "AnalysisControls.h"
#include "InputGain.h"
#include "LookControls.h"
#include "PostProcess.h"
#include "Scene.h"

#include <eacp/Core/Utils/Time.h>

#include <map>
#include <optional>

namespace ShaderVST
{

// A scene that takes longer to load has failed. A slow machine that compiles its
// shaders can need more than a minute.
inline constexpr auto longestSceneLoad = eacp::Time::MS {240000};

// What to draw this frame. Only viewed, so plain spans of a plugin's values do.
struct RenderSettings
{
    // Static, as the registry's are.
    const SceneInfo& scene;

    // In the order of the scene's controls and of Look::getControls(). Whatever is
    // missing is at its default.
    std::span<const float> controls = {};
    std::span<const float> look = {};

    // In the order of Analysis::getControls(), and as above.
    std::span<const float> analysis = {};

    // Static.
    const Palette& palette = getPalettes()[0];

    // Seconds since the last frame.
    float delta = 0.f;

    // Leaves the background out, with colour premultiplied by alpha. Changes nothing
    // for a scene that cannot be transparent.
    bool transparentBackground = false;
};

// The analyzer, the scenes and the post-processing they share, of one view. Message
// thread only. After the device is restored, make a new one.
class Renderer
{
public:
    explicit Renderer(int outputSampleCount,
                      eacp::GPU::Device& deviceToUse = eacp::GPU::Device::shared());
    ~Renderer();

    bool isValid() const noexcept;

    const Analyzer& getAnalyzer() const noexcept { return analyzer; }
    const LoudnessFollower& getLoudness() const noexcept { return loudness; }

    // The audio since the last frame. Keep adding silence when there is none, or the
    // picture stays as it was. The sensitivity is that of the last render().
    void addSamples(MakeASound::ConstChannel monoSamples,
                    double sampleRate) noexcept;
    void addSamples(MakeASound::ConstChannel left,
                    MakeASound::ConstChannel right,
                    double sampleRate) noexcept;

    // Analyzes the samples added so far, then draws into the frame. The scene shown
    // before this one stays loaded. Any other is released, once it is ready: closing
    // one that still loads could block.
    void render(eacp::GPU::Frame& frame, const RenderSettings& settings);

    // Whether the last scene drawn has loaded all it needs. False before the first
    // render(). It becomes true by itself, without drawing.
    bool isSceneReady() const;

    // Whether it loads nothing any more, also not a replacement for what it shows.
    bool isSceneLoaded() const;

    // The last scene drawn, in linear light before the post-processing.
    const std::optional<eacp::GPU::Texture>& getSceneTexture() const noexcept;

private:
    Scene& getScene(const SceneInfo& info);
    void releaseUnusedScenes();
    const eacp::GPU::Buffer& getPaletteColours(const Palette& palette);
    void resize(const eacp::GPU::Frame& frame, const SceneTargetOptions& options);
    int getSampleCount(const SceneTargetOptions& options) const;
    void applyAnalysis(const ControlValues& values) noexcept;

    eacp::GPU::Device& device;
    InputGain inputGain;
    Analyzer analyzer;
    LoudnessFollower loudness;
    BandFollower bands;
    PostProcess postProcess;
    std::map<const SceneInfo*, MakeASound::OwningPointer<Scene>> scenes;
    std::map<const Palette*, eacp::GPU::Buffer> paletteColours;
    std::optional<eacp::GPU::Texture> sceneTexture;
    int sceneSampleCount = 0;

    const SceneInfo* currentScene = nullptr;
    const SceneInfo* previousScene = nullptr;
    float sceneScale = 1.f;
    double time = 0.0;
    double sceneSeconds = 0.0;
};

} // namespace ShaderVST
