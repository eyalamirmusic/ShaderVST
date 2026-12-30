#include "Scene.h"

namespace ShaderVST
{
using namespace eacp::GPU;

RenderPipelineDescriptor SceneTarget::getPipeline(BlendMode blend,
                                                  bool depthTested) const
{
    auto descriptor = RenderPipelineDescriptor {};
    descriptor.colorFormat = PixelFormat::RGBA16Float;
    descriptor.sampleCount = sampleCount;
    descriptor.blendMode = blend;
    descriptor.depth = true;
    descriptor.depthWrite = depthTested;
    descriptor.depthCompare =
        depthTested ? DepthCompare::LessEqual : DepthCompare::Always;
    return descriptor;
}

void Scene::compute(ComputePass&, const SceneFrame&) {}

void Scene::draw(RenderPass&, const SceneFrame&) {}

void Scene::render(Frame& frame, const Texture& target, const SceneFrame& sceneFrame)
{
    {
        auto pass = frame.beginCompute("Scene");
        compute(pass, sceneFrame);
    }

    auto emptiness = sceneFrame.transparentBackground ? 0.f : 1.f;
    auto pass = frame.beginPass(
        target, {.clearColor = {0.f, 0.f, 0.f, emptiness}, .label = "Scene"});
    draw(pass, sceneFrame);
}

} // namespace ShaderVST
