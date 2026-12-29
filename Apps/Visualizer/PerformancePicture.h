#pragma once

#include "RecordedParams.h"

#include <ShaderVST/Performance/PerformanceReader.h>
#include <ShaderVST/Render/Renderer.h>

#include <eacp/GPU/GPU.h>
#include <eacp/Graphics/Image/Image.h>

#include <optional>

namespace ShaderVST
{

struct MovieFormat
{
    double getSeconds(std::int64_t frame) const
    {
        return static_cast<double>(frame) / framesPerSecond;
    }

    // In pixels.
    int width = 1920;
    int height = 1080;

    int framesPerSecond = 60;
};

// A performance's picture, a frame at a time and without a window. It depends on nothing
// but the file and the format, so it is the same every time. Has a renderer and
// parameters of its own. Message thread only.
class PerformancePicture final : public eacp::GPU::GPUView
{
public:
    // The reader must outlive this.
    PerformancePicture(PerformanceReader& readerToUse,
                       const MovieFormat& formatToUse);

    // Pixels per point. Like an editor on a 2x display at 1920 by 1080, and the same
    // picture at any other size.
    static float getPixelScale(const MovieFormat& format);

    // The movie's frames. The last may end after the performance, in silence.
    std::int64_t getNumFrames() const noexcept { return numFrames; }

    // Those before frame 0, which only bring the picture to where it was.
    std::int64_t getNumPreRollFrames() const noexcept { return numPreRollFrames; }

    // What is drawn next. Starts at -getNumPreRollFrames().
    std::int64_t getNextFrame() const noexcept { return nextFrame; }

    // Call it before drawing each frame, until it returns true: false while the scene
    // loads, which needs a running event loop. Throws std::runtime_error, with a message
    // for the user, if the audio is damaged or the GPU fails.
    bool prepareNextFrame();

    // Drawing the view by any other means, once it is prepared, goes on as well.
    eacp::Graphics::Image drawNextFrame();

private:
    enum class Drawing
    {
        Nothing,
        NewScene,
        NextFrame
    };

    void render(eacp::GPU::Frame& frame) override;
    void deviceRestored() override { hasLostDevice = true; }

    std::int64_t getAudioFrame(std::int64_t frame) const;
    void readNextFrame();
    void startScene();

    PerformanceReader& reader;
    MovieFormat format;
    double sampleRate;
    std::int64_t numFrames;
    std::int64_t numPreRollFrames;
    std::int64_t nextFrame;

    VisualizerParams params;
    RecordedParams recordedParams {params};
    std::vector<RecordedControl> appliedControls;
    std::vector<float> sceneValues;
    std::vector<float> lookValues;
    std::vector<float> analysisValues;

    std::vector<float> left;
    std::vector<float> right;

    std::optional<Renderer> renderer;
    const SceneInfo* scene = nullptr;
    Drawing nextDrawing = Drawing::Nothing;
    bool isRead = false;
    bool hasLostDevice = false;
};

} // namespace ShaderVST
