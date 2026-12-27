#include "ModelStage.h"

#include <EACPModels/Animation/Hierarchy.h>
#include <EACPModels/Scene/PunctualLights.h>
#include <EACPModels/Scene/SceneBuilding.h>
#include <EACPModels/Scene/SceneTraversal.h>

#include <algorithm>
#include <cmath>
#include <utility>

namespace ShaderVST
{
using namespace EACPModels;
namespace GPU = eacp::GPU;

namespace
{
constexpr auto fewestInstances = 16;

Vec3 scaled(const Vec3& value, float scale, const Vec3& tint)
{
    return {value.x * tint.x * scale,
            value.y * tint.y * scale,
            value.z * tint.z * scale};
}

bool drawsMeshAlone(const Node& node)
{
    return node.meshIndex >= 0 && node.parent < 0 && node.children.empty()
           && node.skinIndex < 0 && node.weights.empty() && node.instances.empty();
}

Vector<int> findLightNodes(const Model& model)
{
    auto nodes = Vector<int> {};

    visitSceneNodes(model,
                    [&](int index, const Mat4&)
                    {
                        const auto& node = model.nodes[index];

                        if (node.lightIndex >= 0
                            || rectLightFromNodeExtras(node.extras))
                            nodes.add(index);
                    });

    return nodes;
}

struct Pose
{
    Vec3 eye;
    Vec3 target;
    Vec3 up;
    float fov = 0.f;
};

Pose poseOf(const SceneCamera& camera, const Vec3& focus)
{
    auto forward = camera.forward();
    auto reach = std::max(dot(focus - camera.eye, forward), 0.01f);
    auto up =
        Vec3 {camera.view.at(0, 1), camera.view.at(1, 1), camera.view.at(2, 1)};
    return {camera.eye, camera.eye + forward * reach, up, camera.verticalFov};
}

Pose blendPoses(const Pose& a, const Pose& b, float amount)
{
    return {lerp(a.eye, b.eye, amount),
            lerp(a.target, b.target, amount),
            normalize(lerp(a.up, b.up, amount)),
            std::lerp(a.fov, b.fov, amount)};
}
} // namespace

ModelStage::ModelStage(Model modelToUse, StageLook lookToUse, Start start)
    : model(std::move(modelToUse))
    , look(std::move(lookToUse))
{
    for (auto& material: model.materials)
        if (look.twoSidedMaterials.contains(material.name))
            material.doubleSided = true;

    groupRepeatedNodes();
    lightNodes = findLightNodes(model);

    if (start == Start::InSteps)
    {
        upload.emplace(model);
        return;
    }

    keepUploaded(Render::GpuModel::upload(model));
    applyLook();
    prepareExposure();
    step = Step::Done;
}

bool ModelStage::advance()
{
    switch (step)
    {
        case Step::Upload:
            if (upload->advance())
                return true;

            keepUploaded(upload->take());
            upload.reset();
            step = isValid() ? Step::Environment : Step::Done;
            break;

        case Step::Environment:
            applyLook();
            step = Step::Exposure;
            break;

        case Step::Exposure:
            prepareExposure();
            startWarmUp();
            step = Step::WarmUp;
            break;

        case Step::WarmUp:
            if (warmUp->advance())
                return true;

            warmUp.reset();
            renderer.resetTemporalHistory();
            step = Step::Done;
            break;

        case Step::Done:
            break;
    }

    return !isReady();
}

bool ModelStage::isReady() const
{
    return step == Step::Done;
}

void ModelStage::startWarmUp()
{
    auto drawPart = [this](GPU::Frame& frame,
                           const GPU::Texture& target,
                           const Render::RenderOptions& options)
    { draw(frame, target, options); };

    warmUp.emplace(gpuModel, renderer, look.options, look.reflectionProbe, drawPart);
}

void ModelStage::prepareExposure()
{
    auto pipeline = GPU::RenderPipelineDescriptor {};
    pipeline.colorFormat = GPU::PixelFormat::RGBA16Float;
    pipeline.depth = false;

    auto linear = GPU::OverrideValues {};
    Blocks::setToneCurve(linear, Blocks::ToneCurve::None);
    expose.prepare(pipeline, linear);
}

bool ModelStage::isValid() const
{
    return gpuModel.isValid();
}

void ModelStage::groupRepeatedNodes()
{
    auto nodesOfMesh = Vector<Vector<int>> {};
    nodesOfMesh.resize(model.meshes.size());
    instanceOfNode.resize(model.nodes.size());

    for (auto i = 0; i < model.nodes.size(); ++i)
        if (drawsMeshAlone(model.nodes[i]))
            nodesOfMesh[model.nodes[i].meshIndex].add(i);

    for (const auto& members: nodesOfMesh)
        if (members.size() >= fewestInstances)
            addGroup(members);

    for (const auto& node: model.nodes)
        restLocals.add(node.local);
}

void ModelStage::addGroup(const Vector<int>& members)
{
    auto drawn = Node {};
    drawn.name = "ModelStage instances";
    drawn.meshIndex = model.nodes[members[0]].meshIndex;

    for (auto member: members)
    {
        instanceOfNode[member] = {groups.size(), drawn.instances.size()};
        drawn.instances.add(model.nodes[member].local);
        model.nodes[member].meshIndex = -1;
    }

    auto index = model.nodes.size();
    model.nodes.add(std::move(drawn));
    instanceOfNode.add({});
    groups.add({.node = index, .members = members});

    for (auto& scene: model.scenes)
        scene.roots.add(index);
}

void ModelStage::keepUploaded(Render::GpuModel uploaded)
{
    gpuModel = std::move(uploaded);
    restLights = gpuModel.lights;
    lights = restLights;

    for (const auto& material: gpuModel.materials)
        restEmission.add(material.emissiveFactor);

    // The GPU has them now, and decoded pictures take hundreds of megabytes.
    model.images.clear();
    model.meshes.clear();
}

void ModelStage::applyLook()
{
    renderer.setEnvironment(Render::EnvironmentLighting::fromHdr(look.environment));

    if (look.reflectionProbe)
        renderer.setReflectionProbe(*look.reflectionProbe);
    else
        renderer.clearReflectionProbe();

    renderer.recaptureReflectionProbe();
    renderer.resetTemporalHistory();
}

template <typename Handle>
Handle ModelStage::resolve(int index, std::string_view kind, std::string_view name)
{
    if (index < 0)
        unknownNames.add(std::string {kind} + " " + std::string {name});

    return {index};
}

StageNode ModelStage::findNode(std::string_view name)
{
    return resolve<StageNode>(EACPModels::findNode(model, name), "node", name);
}

StageMaterial ModelStage::findMaterial(std::string_view name)
{
    auto found = -1;

    for (auto i = 0; i < model.materials.size() && found < 0; ++i)
        if (model.materials[i].name == name)
            found = i;

    return resolve<StageMaterial>(found, "material", name);
}

StageLight ModelStage::findLight(std::string_view name)
{
    auto found = -1;

    for (auto i = 0; i < lightNodes.size() && found < 0; ++i)
        if (model.nodes[lightNodes[i]].name == name)
            found = i;

    return resolve<StageLight>(found, "light", name);
}

StageCamera ModelStage::findCamera(std::string_view name)
{
    auto node = EACPModels::findNode(model, name);
    auto hasCamera = node >= 0 && model.nodes[node].cameraIndex >= 0;
    return resolve<StageCamera>(hasCamera ? node : -1, "camera", name);
}

const Vector<std::string>& ModelStage::getUnknownNames() const
{
    return unknownNames;
}

void ModelStage::setTranslation(StageNode node, const Vec3& offset)
{
    if (!node.isValid())
        return;

    auto& local = model.nodes[node.index].local;
    auto moved = restLocals[node.index].translation + offset;

    if (local.translation == moved)
        return;

    local.translation = moved;
    nodesMoved = true;

    if (auto group = instanceOfNode[node.index].group; group >= 0)
        groups[group].moved = true;
}

void ModelStage::setRotation(StageNode node, const Vec3& axis, float radians)
{
    if (!node.isValid())
        return;

    auto& local = model.nodes[node.index].local;
    auto turned =
        restLocals[node.index].rotation * Quat::fromAxisAngle(axis, radians);

    if (local.rotation == turned)
        return;

    local.rotation = turned;
    nodesMoved = true;

    if (auto group = instanceOfNode[node.index].group; group >= 0)
        groups[group].moved = true;
}

void ModelStage::setEmissiveScale(StageMaterial material,
                                  float scale,
                                  const Vec3& tint)
{
    if (material.isValid())
        Render::setEmissiveFactor(gpuModel,
                                  material.index,
                                  scaled(restEmission[material.index], scale, tint));
}

void ModelStage::setLightScale(StageLight light, float scale, const Vec3& tint)
{
    if (!light.isValid())
        return;

    const auto& rest = restLights[light.index];
    lights[light.index].intensity = rest.intensity * scale;
    lights[light.index].colour = scaled(rest.colour, 1.f, tint);
    lightsChanged = true;
}

void ModelStage::setView(const StageView& viewToUse)
{
    view = viewToUse;
}

void ModelStage::setLook(StageLook lookToUse)
{
    look = std::move(lookToUse);
    applyLook();
}

StageLook& ModelStage::getLook()
{
    return look;
}

void ModelStage::forgetHistory()
{
    renderer.resetTemporalHistory();
}

void ModelStage::refreshReflections()
{
    renderer.recaptureReflectionProbe();
}

void ModelStage::placeInstances()
{
    for (auto& group: groups)
        if (group.moved)
            placeGroup(group);
}

void ModelStage::placeGroup(InstanceGroup& group)
{
    auto drawn = std::find_if(gpuModel.instances.begin(),
                              gpuModel.instances.end(),
                              [&](const Render::DrawInstance& instance)
                              { return instance.nodeIndex == group.node; });

    if (drawn == gpuModel.instances.end() || drawn->instanceBatches.size() != 1)
        return;

    auto& batch = drawn->instanceBatches[0];
    batch.placements.clear();

    for (auto i = 0; i < group.members.size(); ++i)
    {
        const auto& local = model.nodes[group.members[i]].local;
        batch.matrices[i] =
            Mat4::fromTRS(local.translation, local.rotation, local.scale);
        batch.placements.add(0, batch.matrices[i]);
    }

    const auto& transforms = batch.placements.instancesOf(0).transforms;
    gpuModel.instanceBuffers[batch.transforms] =
        GPU::Device::shared().makeBuffer(transforms, GPU::BufferUsage::Vertex);

    // The renderer's kept shadow maps and trace instances look for movement in
    // a node's matrix alone, so the group's own moves a hair as well.
    constexpr auto hair = 1e-5f;
    group.nudged = !group.nudged;
    model.nodes[group.node].local.translation.x = group.nudged ? hair : 0.f;
    group.moved = false;
}

void ModelStage::updateNodeWorlds()
{
    if (!nodesMoved)
        return;

    nodeWorlds = worldMatrices(model);
    nodesMoved = false;
}

void ModelStage::updateLights()
{
    if (!lightsChanged)
        return;

    Render::replaceLights(gpuModel, lights);
    lightsChanged = false;
}

SceneCamera ModelStage::makeCamera() const
{
    auto worlds = Span<const Mat4> {nodeWorlds.data(), nodeWorlds.getSize()};
    auto from = view.from.isValid() ? view.from.index : firstCameraNode(model);
    auto camera = cameraAtNode(model, from, worlds).value_or(SceneCamera {});
    auto pose = poseOf(camera, look.focus);

    if (view.to.isValid())
        if (auto other = cameraAtNode(model, view.to.index, worlds))
            pose = blendPoses(
                pose, poseOf(*other, look.focus), std::clamp(view.blend, 0.f, 1.f));

    auto away = pose.eye - pose.target;
    auto right = normalize(cross(pose.up, away));
    auto orbit = Quat::fromAxisAngle({0.f, 1.f, 0.f}, view.orbitYaw)
                 * Quat::fromAxisAngle(right, -view.orbitPitch);

    camera.eye = pose.target + orbit * away * std::max(view.distance, 0.01f);
    camera.view = Mat4::lookAt(camera.eye, pose.target, orbit * pose.up);
    camera.verticalFov = pose.fov;
    return camera;
}

const GPU::Texture* ModelStage::getDrawnScene() const
{
    if (const auto* upscaled = renderer.temporalUpscaling().getResult())
        return upscaled;

    if (const auto* resolved = renderer.temporalAntialiasing().getResult())
        return resolved;

    return renderer.hdrTarget();
}

void ModelStage::render(GPU::Frame& frame, const GPU::Texture& target)
{
    if (isReady() && isValid() && target.isValid())
        draw(frame, target, look.options);
}

void ModelStage::draw(GPU::Frame& frame,
                      const GPU::Texture& target,
                      Render::RenderOptions options)
{
    placeInstances();
    updateNodeWorlds();
    updateLights();

    auto deformation = Render::ModelDeformation {};
    deformation.nodeWorldMatrices = {nodeWorlds.data(), nodeWorlds.getSize()};

    // hdrTarget() holds plain light only without the weighted resolve.
    options.lumaWeightedResolve = false;

    {
        auto redirect = GPU::Frame::Redirect {frame, target, 1.f};
        renderer.render(frame, gpuModel, makeCamera(), options, deformation);
    }

    const auto* scene = getDrawnScene();

    if (scene == nullptr)
        return;

    expose.sceneImage = *scene;
    expose.bloom.image = *scene;
    expose.bloom.parameters = Vec4 {};
    expose.exposure = options.exposure;

    auto descriptor = GPU::RenderPassDescriptor {};
    descriptor.label = "Model stage";
    auto pass = frame.beginPass(target, descriptor);
    expose.draw(pass);
}

bool ModelStage::isTracingRays() const
{
    return look.options.anyRayTracing() && renderer.drawsRayTracing(look.options);
}

const Render::SceneDraws& ModelStage::getSceneDraws() const
{
    return renderer.lastSceneDraws();
}

} // namespace ShaderVST
