#include "../Common/ModelledScenes.h"
#include "ShaderLoads.h"

#include <Snapshot/HeadlessRenderer.h>
#include <Visualizer/EditorShaders.h>
#include <Visualizer/VisualizerPlugin.h>

#include <ShaderVST/Scenes/Registry.h>

#include <eacp/Core/Threads/EventLoop.h>
#include <eacp/GPU/Codegen/ShaderWarmUp.h>

#include <NanoTest/NanoTest.h>

#include <iostream>
#include <string>

using namespace nano;
using namespace ShaderVST;
using namespace eacp::GPU;

namespace
{
constexpr auto pictureWidth = 320;
constexpr auto pictureHeight = 180;
constexpr auto longestWarmUp = eacp::Time::MS {60000};

// CMakeLists.txt has ctest report the suite as skipped where this prints.
bool canCheck()
{
    auto& device = Device::shared();
    auto canDraw = device.isValid() && device.supportsReadback();

    if (!SHADERVST_SHADERS_ARE_PRECOMPILED)
        std::cout << "  NOT CHECKED  this build precompiles no shaders" << std::endl;
    else if (!canDraw)
        std::cout << "  NOT CHECKED  there is no GPU to draw with" << std::endl;

    return SHADERVST_SHADERS_ARE_PRECOMPILED && canDraw;
}

void checkNothingCompiled(const ShaderLoads& loads, const std::string& user)
{
    for (auto& shader: loads.getCompiledFromSource())
        check(false, user + " compiles " + shader + " from source");
}

struct EmptyScene final : Scene
{
    void prepare(Device&, const Analyzer&, const SceneTarget&) override {}
};

const SceneInfo emptyPicture = {.id = "empty",
                                .name = "Empty",
                                .category = "Test",
                                .controls = {},
                                .create = makeScene<EmptyScene>,
                                .transparency = Transparency::Light};

// Also at the ends of the controls, which can choose other shaders.
void drawEverything(const SceneInfo& scene)
{
    auto renderer = HeadlessRenderer {scene, pictureWidth, pictureHeight};
    renderer.playMusic(0.2);

    renderer.transparentBackground = true;
    renderer.playMusic(0.1);
    renderer.transparentBackground = false;

    for (auto isHighest: {false, true})
    {
        for (auto& control: scene.controls)
            renderer.controls.set(control.id, isHighest ? control.max : control.min);

        renderer.playMusic(0.2);
        renderer.waitUntilLoaded();
        renderer.playMusic(0.2);
    }
}

void drawEditor()
{
    auto plugin = VisualizerPlugin {};
    auto spec = MakeASound::ProcessSpec {};
    spec.sampleRate = 48000.0;
    plugin.prepare(spec);

    auto editor = plugin.createEditor();
    auto& host = dynamic_cast<eacp::UI::ComponentHost&>(editor->view());
    host.setAnimationClockEnabled(false);
    host.setBounds({0.f, 0.f, 960.f, 600.f});
    host.resized();
    editor->onAttached();

    for (auto frame = 0; frame < 30; ++frame)
    {
        host.advanceAnimations(1.0 / 60.0);
        host.renderToImage(1.f);
    }

    editor->onRemoved();
}
} // namespace

// First, so that what every scene shares is not blamed on one of them.
auto tShared = test("PrecompiledShaders/coverTheAnalysisAndThePostProcessing") = []
{
    if (!canCheck())
        return;

    auto loads = ShaderLoads {};
    drawEverything(emptyPicture);

    checkNothingCompiled(loads, "the renderer");
    check(!loads.getPrecompiled().empty());
};

auto tScenes = test("PrecompiledShaders/coverEachScene") = []
{
    if (!canCheck())
        return;

    for (auto* scene: getScenes())
    {
        auto id = std::string {scene->id};

        if (isModelled(id) && leavesOut(id))
            continue;

        auto loads = ShaderLoads {};
        drawEverything(*scene);
        checkNothingCompiled(loads, "the scene " + id);
        check(!loads.getPrecompiled().empty(), id + " loads precompiled shaders");
    }
};

auto tEditor = test("PrecompiledShaders/coverTheEditor") = []
{
    if (!canCheck())
        return;

    auto loads = ShaderLoads {};
    drawEditor();
    checkNothingCompiled(loads, "the editor");
    check(!loads.getPrecompiled().empty());
};

// One frame of the editor does not need every one of them.
auto tControls = test("PrecompiledShaders/coverEveryShaderOfTheControls") = []
{
    if (!canCheck())
        return;

    auto loads = ShaderLoads {};
    auto warmUp = ShaderWarmUp {};
    warmUp.addGraphs("editor", &forEachEditorShaderGraph).start();

    check(eacp::Threads::runEventLoopUntil(
        [&] { return warmUp.progress().isFinished(); }, longestWarmUp));
    check(warmUp.progress().state == ShaderWarmUp::State::done);
    checkNothingCompiled(loads, "the editor");
};
