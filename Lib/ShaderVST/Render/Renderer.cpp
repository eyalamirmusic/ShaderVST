#include "Renderer.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace ShaderVST
{
namespace
{
using namespace eacp::GPU;

constexpr auto preferredSampleCount = 4;
constexpr auto fadeInSeconds = 0.35;

// Where a level reads 1, after the tilt. Loudly mastered music just reaches it.
constexpr auto topDecibels = -16.0;

float getFadeIn(double seconds)
{
    auto progress = static_cast<float>(std::min(seconds / fadeInSeconds, 1.0));
    return progress * progress * (3.f - 2.f * progress);
}
} // namespace

Renderer::Renderer(int outputSampleCount, Device& deviceToUse)
    : device(deviceToUse)
    , analyzer(rendererAnalyzerOptions, device)
    , postProcess(device, outputSampleCount)
{
    applyAnalysis({Analysis::getControls(), {}});
}

Renderer::~Renderer() = default;

bool Renderer::isValid() const noexcept
{
    return device.isValid() && analyzer.isValid();
}

bool Renderer::isSceneReady() const
{
    auto found = scenes.find(currentScene);
    return found != scenes.end() && found->second->isReady();
}

bool Renderer::isSceneLoaded() const
{
    auto found = scenes.find(currentScene);
    return found != scenes.end() && found->second->canRelease();
}

const std::optional<Texture>& Renderer::getSceneTexture() const noexcept
{
    return sceneTexture;
}

void Renderer::addSamples(MakeASound::ConstChannel monoSamples,
                          double sampleRate) noexcept
{
    auto use = [&](MakeASound::ConstChannel samples, MakeASound::ConstChannel)
    {
        analyzer.addSamples(samples, sampleRate);
        loudness.addSamples(samples, sampleRate);
        bands.addSamples(samples, samples, sampleRate, analyzer.getOptions());
    };

    if (sampleRate > 0.0)
        inputGain.apply(monoSamples, monoSamples, sampleRate, use);
}

void Renderer::addSamples(MakeASound::ConstChannel left,
                          MakeASound::ConstChannel right,
                          double sampleRate) noexcept
{
    auto use = [&](MakeASound::ConstChannel leftSamples,
                   MakeASound::ConstChannel rightSamples)
    {
        analyzer.addSamples(leftSamples, rightSamples, sampleRate);
        loudness.addSamples(leftSamples, rightSamples, sampleRate);
        bands.addSamples(
            leftSamples, rightSamples, sampleRate, analyzer.getOptions());
    };

    if (sampleRate > 0.0)
        inputGain.apply(left, right, sampleRate, use);
}

void Renderer::applyAnalysis(const ControlValues& values) noexcept
{
    inputGain.setDecibels(values.getFloat(Analysis::sensitivity));
    analyzer.setAttackSeconds(values.getFloat(Analysis::attack) / 1000.f);
    analyzer.setReleaseSeconds(values.getFloat(Analysis::release) / 1000.f);
    analyzer.setTiltDecibelsPerOctave(values.getFloat(Analysis::tilt));
    analyzer.setDecibelRange(topDecibels - values.getFloat(Analysis::range),
                             topDecibels);
    analyzer.setPeakHoldSeconds(values.getFloat(Analysis::peakHold));
}

void Renderer::render(Frame& frame, const RenderSettings& settings)
{
    auto& info = settings.scene;
    resize(frame, info.target);

    if (&info != currentScene)
    {
        previousScene = std::exchange(currentScene, &info);
        sceneSeconds = 0.0;
    }

    releaseUnusedScenes();
    auto& scene = getScene(info);

    time += settings.delta;

    if (scene.isReady())
        sceneSeconds += settings.delta;
    else
        sceneSeconds = 0.0;

    applyAnalysis({Analysis::getControls(), settings.analysis});

    {
        auto pass = frame.beginCompute("Analysis");
        analyzer.encode(pass, settings.delta);
    }

    auto transparency =
        settings.transparentBackground ? info.transparency : Transparency::None;

    auto sceneFrame =
        SceneFrame {.analyzer = analyzer,
                    .controls = ControlValues {info.controls, settings.controls},
                    .palette = settings.palette,
                    .paletteColours = getPaletteColours(settings.palette),
                    .loudness = loudness.getLoudness(),
                    .bandLevels = bands.getLevels(),
                    .time = static_cast<float>(time),
                    .delta = settings.delta,
                    .width = sceneTexture->width(),
                    .height = sceneTexture->height(),
                    .pixelScale = frame.backingScale() * sceneScale,
                    .transparentBackground = transparency != Transparency::None};
    scene.render(frame, *sceneTexture, sceneFrame);

    postProcess.render(frame,
                       *sceneTexture,
                       {Look::getControls(), settings.look},
                       getFadeIn(sceneSeconds),
                       time,
                       transparency);
}

Scene& Renderer::getScene(const SceneInfo& info)
{
    auto& scene = scenes[&info];

    if (scene == nullptr)
    {
        scene = info.create();
        scene->prepare(device, analyzer, {getSampleCount(info.target)});
    }

    return *scene;
}

// The device keeps what earlier frames still use until the GPU is done with it.
void Renderer::releaseUnusedScenes()
{
    auto isUnused = [this](const auto& entry)
    {
        auto& [info, scene] = entry;
        return info != currentScene && info != previousScene && scene->canRelease();
    };

    std::erase_if(scenes, isUnused);
}

const Buffer& Renderer::getPaletteColours(const Palette& palette)
{
    if (auto found = paletteColours.find(&palette); found != paletteColours.end())
        return found->second;

    auto table = getPaletteTable(palette);
    auto buffer = device.makeBuffer(table.data(),
                                    static_cast<std::int64_t>(sizeof(table)),
                                    BufferUsage::Storage);
    return paletteColours.emplace(&palette, std::move(buffer)).first->second;
}

int Renderer::getSampleCount(const SceneTargetOptions& options) const
{
    auto isMultisampled =
        options.multisampled && device.supportsSampleCount(preferredSampleCount);
    return isMultisampled ? preferredSampleCount : 1;
}

void Renderer::resize(const Frame& frame, const SceneTargetOptions& options)
{
    auto pixels = frame.pixelSize();
    sceneScale = std::min(
        1.f, std::sqrt(options.mostPixels / std::max(pixels.x * pixels.y, 1.f)));

    auto width = std::max(static_cast<int>(std::lround(pixels.x * sceneScale)), 1);
    auto height = std::max(static_cast<int>(std::lround(pixels.y * sceneScale)), 1);
    auto sampleCount = getSampleCount(options);

    if (sceneTexture && sceneTexture->width() == width
        && sceneTexture->height() == height && sceneSampleCount == sampleCount)
        return;

    auto descriptor = TextureDescriptor {};
    descriptor.width = width;
    descriptor.height = height;
    descriptor.format = TextureFormat::RGBA16Float;
    descriptor.renderTarget = true;
    descriptor.depth = true;
    descriptor.sampleCount = sampleCount;
    sceneTexture.emplace(device.makeTexture(descriptor));
    sceneSampleCount = sampleCount;
}

} // namespace ShaderVST
