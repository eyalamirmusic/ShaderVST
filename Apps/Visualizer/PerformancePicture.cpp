#include "PerformancePicture.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <utility>

namespace ShaderVST
{
namespace
{
// Of an editor at its first size, about.
constexpr auto shorterSideInPoints = 540.f;

// A new renderer fades its first scene in, which must be over when the movie begins.
constexpr auto shortestPreRollSeconds = 0.4;

// Against a product that is a hair off a whole number.
constexpr auto rounding = 1.0e-6;

std::int64_t roundUp(double value)
{
    return static_cast<std::int64_t>(std::ceil(value - rounding));
}
} // namespace

PerformancePicture::PerformancePicture(PerformanceReader& readerToUse,
                                       const MovieFormat& formatToUse)
    : reader(readerToUse)
    , format(formatToUse)
    , sampleRate(reader.getInfo().format.sampleRate)
    , numFrames(roundUp(reader.getInfo().getSeconds() * format.framesPerSecond))
{
    auto preRoll = static_cast<double>(reader.getNumPreRollFrames()) / sampleRate;
    numPreRollFrames =
        roundUp(std::max(preRoll, shortestPreRollSeconds) * format.framesPerSecond);
    nextFrame = -numPreRollFrames;

    auto scale = getPixelScale(format);
    setSampleCount(1);
    setBounds({0.f,
               0.f,
               static_cast<float>(format.width) / scale,
               static_cast<float>(format.height) / scale});
}

float PerformancePicture::getPixelScale(const MovieFormat& format)
{
    return static_cast<float>(std::min(format.width, format.height))
           / shorterSideInPoints;
}

bool PerformancePicture::prepareNextFrame()
{
    if (!isRead)
        readNextFrame();

    if (&params.getScene() != scene)
        startScene();

    if (hasLostDevice || !renderer || !renderer->isValid())
        throw std::runtime_error("The GPU could not draw the picture.");

    nextDrawing = Drawing::NextFrame;
    return renderer->isSceneLoaded();
}

eacp::Graphics::Image PerformancePicture::drawNextFrame()
{
    return renderToImage(getPixelScale(format));
}

std::int64_t PerformancePicture::getAudioFrame(std::int64_t frame) const
{
    return static_cast<std::int64_t>(
        std::floor(format.getSeconds(frame) * sampleRate + rounding));
}

// A frame shows what sounds while it is seen, and the controls as they are at its end.
void PerformancePicture::readNextFrame()
{
    auto start = getAudioFrame(nextFrame);
    auto end = getAudioFrame(nextFrame + 1);
    auto size = static_cast<std::size_t>(end - start);
    left.resize(size);
    right.resize(size);

    float* channels[] = {left.data(), right.data()};
    reader.readAudio(start, static_cast<int>(size), channels);

    if (reader.getInfo().format.numChannels == 1)
        right = left;

    auto& controls = reader.getControls(end - 1);

    if (controls != appliedControls)
    {
        recordedParams.apply(controls);
        appliedControls = controls;
    }

    params.getSceneControls().copyValuesTo(sceneValues);
    params.look.copyValuesTo(lookValues);
    params.analysis.copyValuesTo(analysisValues);
    isRead = true;
}

// Makes the renderer load the scene, without any time passing.
void PerformancePicture::startScene()
{
    scene = &params.getScene();
    nextDrawing = Drawing::NewScene;
    drawNextFrame();
}

void PerformancePicture::render(eacp::GPU::Frame& frame)
{
    if (!frame.isValid())
        return;

    auto drawing = std::exchange(nextDrawing, Drawing::Nothing);

    if (drawing != Drawing::Nothing && !renderer)
        renderer.emplace(sampleCount());

    if (drawing == Drawing::Nothing || !renderer->isValid())
    {
        auto alpha = format.transparentBackground ? 0.f : 1.f;
        frame.beginPass({.clearColor = {0.f, 0.f, 0.f, alpha}});
        return;
    }

    auto advances = drawing == Drawing::NextFrame;

    if (advances)
    {
        auto size = static_cast<int>(left.size());
        renderer->addSamples({left.data(), size}, {right.data(), size}, sampleRate);
        ++nextFrame;
        isRead = false;
    }

    renderer->render(
        frame,
        {.scene = params.getScene(),
         .controls = sceneValues,
         .look = lookValues,
         .analysis = analysisValues,
         .palette = params.getPalette(),
         .delta = advances ? 1.f / static_cast<float>(format.framesPerSecond) : 0.f,
         .transparentBackground = format.transparentBackground});
}

} // namespace ShaderVST
