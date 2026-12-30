#pragma once

#include "Transparency.h"

#include <ShaderVST/Controls/ControlValues.h>

#include <MakeASound/GPU/MakeASoundGPU.h>

namespace ShaderVST
{

// Bloom, exposure, a vignette, tone mapping, gamma and grain, from a linear-light
// texture to the frame's own target.
class PostProcess
{
public:
    PostProcess(eacp::GPU::Device& deviceToUse, int outputSampleCount);
    ~PostProcess();

    // The look is of Look::getControls(). The brightness scales the result, 1 being
    // all of it. The time, in seconds, moves the grain. Without transparency the
    // result is opaque, and else its colour is premultiplied by its alpha.
    void render(eacp::GPU::Frame& frame,
                const eacp::GPU::Texture& scene,
                const ControlValues& look,
                float brightness,
                double time,
                Transparency transparency = Transparency::None);

private:
    struct Shaders;

    void resize(int sceneWidth, int sceneHeight);
    void shrink(eacp::GPU::Frame& frame,
                const eacp::GPU::Texture& scene,
                float threshold);
    void spread(eacp::GPU::Frame& frame);

    eacp::GPU::Device& device;
    MakeASound::OwningPointer<Shaders> shaders;
    MakeASound::Vector<eacp::GPU::Texture> levels;
    int width = 0;
    int height = 0;
};

} // namespace ShaderVST
