#pragma once

#include "ModelUpload.h"
#include "StageLook.h"
#include "StageWarmUp.h"

#include <EACPModels/Model/Model.h>
#include <EACPModelsBlocks/Bloom/BloomComposite.h>

#include <optional>
#include <string>
#include <string_view>

namespace ShaderVST
{

// A named part, resolved once. An invalid handle changes nothing.
template <typename Part>
struct StageHandle
{
    bool isValid() const { return index >= 0; }

    int index = -1;
};

using StageNode = StageHandle<struct StageNodePart>;
using StageMaterial = StageHandle<struct StageMaterialPart>;
using StageLight = StageHandle<struct StageLightPart>;
using StageCamera = StageHandle<struct StageCameraPart>;

struct StageView
{
    // Without a `to`, `from` alone.
    StageCamera from;
    StageCamera to;
    float blend = 0.f;

    // Radians about the look's focus.
    float orbitYaw = 0.f;
    float orbitPitch = 0.f;

    // Times the camera's distance from the focus.
    float distance = 1.f;
};

// A model drawn as linear light by eacpmodels' PBR renderer, its named parts
// moved and lit from their stored values. Everything runs on the GPU's thread
// (the main one). After GPUView::onDeviceRestored, make another.
class ModelStage
{
public:
    enum class Start
    {
        // The constructor and the first picture do everything, in half a second.
        AtOnce,
        // advance() does it. Until then only find parts and move nodes.
        InSteps
    };

    ModelStage(EACPModels::Model modelToUse,
               StageLook lookToUse,
               Start start = Start::AtOnce);

    ModelStage(const ModelStage&) = delete;
    ModelStage& operator=(const ModelStage&) = delete;

    // The next step, with no frame open. False once nothing is left to do.
    bool advance();

    // Whether render() draws, or never will: see isValid().
    bool isReady() const;
    bool isValid() const;

    StageNode findNode(std::string_view name);
    StageMaterial findMaterial(std::string_view name);

    // A light goes by its node's name.
    StageLight findLight(std::string_view name);
    StageCamera findCamera(std::string_view name);

    // What the find functions were asked for and the model lacks, each as
    // "node Woofer_X".
    const EACPModels::Vector<std::string>& getUnknownNames() const;

    // Offsets from rest: metres along the parent's axes, and a turn about the
    // node's own.
    void setTranslation(StageNode node, const EACPModels::Vec3& offset);
    void setRotation(StageNode node, const EACPModels::Vec3& axis, float radians);

    // Times the stored emission.
    void setEmissiveScale(StageMaterial material,
                          float scale,
                          const EACPModels::Vec3& tint = {1.f, 1.f, 1.f});

    // Times the stored intensity and colour.
    void setLightScale(StageLight light,
                       float scale,
                       const EACPModels::Vec3& tint = {1.f, 1.f, 1.f});

    void setView(const StageView& viewToUse);
    void setLook(StageLook lookToUse);
    StageLook& getLook();

    // Call after a cut, or the frames before it show through.
    void forgetHistory();

    // The probe is captured once: call when the lighting changed for good.
    void refreshReflections();

    // Fills an RGBA16Float renderTarget texture with linear light times the
    // look's exposure, not tone mapped. With no pass open.
    void render(eacp::GPU::Frame& frame, const eacp::GPU::Texture& target);

    // Whether the last render() drew ray tracing.
    bool isTracingRays() const;
    const EACPModels::Render::SceneDraws& getSceneDraws() const;

private:
    struct Instance
    {
        int group = -1;
        int index = -1;
    };

    // Nodes that share a mesh, drawn as the instances of one node.
    struct InstanceGroup
    {
        int node = -1;
        EACPModels::Vector<int> members;
        bool moved = false;
        bool nudged = false;
    };

    enum class Step
    {
        Upload,
        Environment,
        Exposure,
        WarmUp,
        Done
    };

    void applyLook();
    void groupRepeatedNodes();
    void addGroup(const EACPModels::Vector<int>& members);
    void keepUploaded(EACPModels::Render::GpuModel uploaded);
    void prepareExposure();
    void startWarmUp();
    void draw(eacp::GPU::Frame& frame,
              const eacp::GPU::Texture& target,
              EACPModels::Render::RenderOptions options);
    void placeInstances();
    void placeGroup(InstanceGroup& group);
    void updateNodeWorlds();
    void updateLights();
    EACPModels::SceneCamera makeCamera() const;
    const eacp::GPU::Texture* getDrawnScene() const;

    template <typename Handle>
    Handle resolve(int index, std::string_view kind, std::string_view name);

    EACPModels::Model model;
    StageLook look;
    StageView view;
    EACPModels::Render::GpuModel gpuModel;
    EACPModels::Render::Renderer renderer;
    EACPModels::Blocks::BloomCompositeProgram expose;

    EACPModels::Vector<EACPModels::TRS> restLocals;
    EACPModels::Vector<EACPModels::Vec3> restEmission;
    EACPModels::Vector<EACPModels::PunctualLight> restLights;
    EACPModels::Vector<EACPModels::PunctualLight> lights;
    EACPModels::Vector<int> lightNodes;
    EACPModels::Vector<Instance> instanceOfNode;
    EACPModels::Vector<InstanceGroup> groups;
    EACPModels::Vector<EACPModels::Mat4> nodeWorlds;
    EACPModels::Vector<std::string> unknownNames;
    bool nodesMoved = true;
    bool lightsChanged = false;

    // Last, as they use the rest.
    Step step = Step::Upload;
    std::optional<ModelUpload> upload;
    std::optional<StageWarmUp> warmUp;
};

} // namespace ShaderVST
