#pragma once

#include <EACPModels/Model/Model.h>
#include <EACPModelsRender/GpuModel.h>
#include <EACPModelsRender/Renderer.h>

#include <functional>
#include <optional>

namespace ShaderVST
{

// Draws small pictures nobody sees, each with a part of the model, so that a stage's
// pipelines, lighting and reflections are made a few at a time.
class StageWarmUp
{
public:
    using Draw =
        std::function<void(eacp::GPU::Frame& frame,
                           const eacp::GPU::Texture& target,
                           const EACPModels::Render::RenderOptions& options)>;

    // Everything must outlive this. The model's instances are whole again only once
    // it is over.
    StageWarmUp(
        EACPModels::Render::GpuModel& gpuModelToUse,
        EACPModels::Render::Renderer& rendererToUse,
        const EACPModels::Render::RenderOptions& optionsToUse,
        std::optional<EACPModels::Render::ReflectionProbeSettings> probeToUse,
        Draw drawToUse);

    // With no frame open. False once nothing is left to do.
    bool advance();

private:
    enum class Part
    {
        Environment,
        Sky,
        Antialiasing,
        Shadows,
        Materials,
        Probe,
        ReflectiveMaterials,
        WholeModel,
        Everything,
        Done
    };

    struct Sample
    {
        int instance = 0;
        int primitive = 0;
    };

    static EACPModels::Vector<Sample>
        findSamples(const EACPModels::Render::GpuModel& model);

    void drawPart();
    void draw(const EACPModels::Render::RenderOptions& shownOptions);
    void drawSample(const Sample& sample);
    void inFrame(const std::function<void(eacp::GPU::Frame&)>& work);
    void goToNextPart();

    EACPModels::Render::GpuModel& gpuModel;
    EACPModels::Render::Renderer& renderer;
    EACPModels::Render::RenderOptions options;
    std::optional<EACPModels::Render::ReflectionProbeSettings> probe;
    Draw drawStage;
    std::optional<eacp::GPU::Texture> target;

    EACPModels::Vector<EACPModels::Render::DrawInstance> instances;

    // Between them they need every pipeline the model does.
    EACPModels::Vector<Sample> samples;
    int nextSample = 0;
    Part part = Part::Environment;
};

} // namespace ShaderVST
