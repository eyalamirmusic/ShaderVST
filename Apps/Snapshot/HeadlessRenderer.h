#pragma once

#include "SyntheticMusic.h"

#include <ShaderVST/Render/Renderer.h>

#include <eacp/Graphics/Image/Image.h>

#include <string>

namespace ShaderVST
{

// A scene at 60 frames a second, without a window or a host.
class HeadlessRenderer final : private eacp::GPU::GPUView
{
public:
    // The size is in pixels, and the scale in pixels per point. Plays SyntheticMusic
    // until setMusic().
    HeadlessRenderer(const SceneInfo& sceneToUse,
                     int width,
                     int height,
                     float scaleToUse = 1.f);

    void setMusic(MakeASound::OwningPointer<MusicSource> musicToUse);

    // Takes control=value for the scene's controls and the shared ones. Throws for an
    // unknown control or value.
    void applySetting(const std::string& setting);

    // Draws a first frame if there was none, then blocks until the scene has loaded
    // all it needs. Throws if that takes a minute. Playing calls it first.
    void waitUntilReady();

    // Also for what a scene loads while it already draws, such as another quality of
    // its model. That starts with the first frame that is played after the change.
    void waitUntilLoaded();

    // Draws every frame in between and returns the last. At least one frame.
    eacp::Graphics::Image playMusic(double seconds);
    eacp::Graphics::Image playSilence(double seconds);

    // The last frame, with no time passed since.
    eacp::Graphics::Image drawAgain();

    // Empty before the first frame.
    const std::optional<Renderer>& getRenderer() const noexcept { return renderer; }

    ControlState controls;
    ControlState look;
    ControlState analysis;
    const Palette* palette = &getPalettes()[0];
    bool transparentBackground = false;

private:
    void render(eacp::GPU::Frame& frame) override;
    void deviceRestored() override { renderer.reset(); }

    void waitUntil(bool (Renderer::*isDone)() const);
    eacp::Graphics::Image play(double seconds, bool withMusic);

    const SceneInfo& scene;
    float scale;
    MakeASound::OwningPointer<MusicSource> music;
    MakeASound::Buffer block;
    bool hasNewBlock = false;
    std::optional<Renderer> renderer;
};

} // namespace ShaderVST
