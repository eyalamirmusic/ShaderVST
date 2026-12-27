#pragma once

#include <ShaderVST/Models/ModelStage.h>

#include <EACPModelsBlocks/Bloom/Bloom.h>

#include <optional>
#include <string>

namespace ShaderVST
{

enum class SnapshotScene
{
    HiFi,
    Kinetic,
    NeonAlley
};

// Draws a stage off-screen at a size of its own, whatever the view's is.
class SnapshotView final : public eacp::GPU::GPUView
{
public:
    SnapshotView(EACPModels::Model model,
                 SnapshotScene sceneToUse,
                 StageQuality quality);

    ModelStage& getStage();
    void setPictureSize(int width, int height);

    // 0 is silence and 1 the loudest, posing every part the scene names.
    void setPose(float amount);

    eacp::Graphics::Image develop() const;

    void render(eacp::GPU::Frame& frame) override;

private:
    void poseHiFi(float amount);
    void poseKinetic(float amount);
    void poseNeonAlley(float amount);

    SnapshotScene scene;
    ModelStage stage;
    EACPModels::Blocks::Bloom bloom;
    EACPModels::Blocks::BloomCompositeProgram composite;
    std::optional<eacp::GPU::Texture> light;
    std::optional<eacp::GPU::Texture> picture;
    EACPModels::Vector<StageNode> balls;
};

} // namespace ShaderVST
