#pragma once

#include <EACPModels/Model/Model.h>
#include <EACPModelsBlocks/Textures/ImageTextures.h>
#include <EACPModelsRender/GpuModel.h>

#include <future>
#include <optional>

namespace ShaderVST
{

// What GpuModel::upload() does, in steps of some milliseconds on the GPU's thread,
// with the work that needs no GPU on another one.
class ModelUpload
{
public:
    // Its meshes, materials and pictures must stay as they are, and where they are,
    // until the upload is over. Its nodes may move once a step was taken.
    explicit ModelUpload(EACPModels::Model& modelToUse);

    // False once nothing is left to do. Never waits for the other thread.
    bool advance();

    EACPModels::Render::GpuModel take();

private:
    struct Prepared
    {
        EACPModels::Vector<EACPModels::Blocks::PreparedImageTexture> textures;
        EACPModels::Render::TraceGeometry traceGeometry;
    };

    bool needsWholeUpload() const;
    void uploadOutline();
    void startPreparing();
    bool isPreparing() const;
    bool uploadNextPart();
    void uploadMesh(int index);

    EACPModels::Model& model;
    EACPModels::Render::GpuModel gpuModel;
    std::optional<Prepared> prepared;
    int nextMesh = 0;
    bool started = false;

    // Last, as its thread reads the model.
    std::future<Prepared> preparing;
};

} // namespace ShaderVST
