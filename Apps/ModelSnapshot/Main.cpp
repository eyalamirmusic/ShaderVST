#include "SnapshotView.h"

#include <ShaderVST/Models/StageAssets.h>

#include <eacp/Core/App/Args.h>
#include <eacp/Core/Utils/Time.h>

#include <iostream>
#include <utility>

namespace
{
using namespace ShaderVST;

constexpr auto settlingFrames = 60;

struct Arguments
{
    SnapshotScene scene = SnapshotScene::HiFi;
    eacp::FilePath output;
    std::string camera = "Hero";
    StageQuality quality = StageQuality::High;
    float pose = 0.f;
    int frames = 60;
    int width = 1280;
    int height = 720;
    bool moving = false;
};

int fail(const std::string& reason)
{
    std::cerr << "ShaderVSTModelSnapshot: " << reason << "\n";
    return 1;
}

std::string modelFileOf(SnapshotScene scene)
{
    if (scene == SnapshotScene::NeonAlley)
        return "NeonAlley.glb";

    return scene == SnapshotScene::HiFi ? "HiFi.glb" : "Kinetic.glb";
}

void measureFrames(SnapshotView& view, const Arguments& arguments)
{
    auto wall = eacp::Time::Samples {};
    auto gpu = eacp::Time::Samples {};

    for (auto frame = 0; frame < settlingFrames + arguments.frames; ++frame)
    {
        auto taken = eacp::Time::Stopwatch {};

        if (arguments.moving)
            view.setPose(arguments.pose * static_cast<float>(frame % 30) / 29.f);

        view.renderToImage(1.f);

        if (frame < settlingFrames)
            continue;

        wall.add(taken.elapsedMilliseconds());
        gpu.add(eacp::GPU::Device::shared().lastFrameTimings().milliseconds);
    }

    const auto& draws = view.getStage().getSceneDraws();
    std::cout << "median GPU " << gpu.median() << " ms, frame with its wait "
              << wall.median() << " ms at " << arguments.width << "x"
              << arguments.height << "\n"
              << draws.draws << " draws, " << draws.instances << " instances, "
              << (view.getStage().isTracingRays() ? "ray traced"
                                                  : "shadow maps and probe")
              << "\n";

    for (const auto& pass: eacp::GPU::Device::shared().lastFrameTimings().passes)
        std::cout << "  " << pass.label << " " << pass.milliseconds << " ms\n";
}

int takeSnapshot(const Arguments& arguments)
{
    if (!eacp::GPU::Device::shared().isValid())
        return fail("no GPU device");

    auto importing = eacp::Time::Stopwatch {};
    auto result = importStageModel(modelFileOf(arguments.scene));

    if (!result.model)
        return fail(result.error);

    auto importTime = importing.elapsedMilliseconds();
    auto uploading = eacp::Time::Stopwatch {};
    auto view =
        SnapshotView {std::move(*result.model), arguments.scene, arguments.quality};
    std::cout << "imported in " << importTime << " ms, uploaded in "
              << uploading.elapsedMilliseconds() << " ms\n";

    auto& stage = view.getStage();
    view.setPictureSize(arguments.width, arguments.height);
    stage.setView({.from = stage.findCamera(arguments.camera), .to = {}});
    view.setPose(arguments.pose);

    for (const auto& name: stage.getUnknownNames())
        return fail("the model has no " + name);

    measureFrames(view, arguments);
    view.develop().save(arguments.output);
    return 0;
}
} // namespace

int main(int argc, char** argv)
{
    auto arguments = Arguments {};
    auto cli = eacp::Args::Parser {"ShaderVSTModelSnapshot",
                                   "Renders a scene off-screen and times it."};
    cli.positional(arguments.scene, "scene", "HiFi, Kinetic or NeonAlley");
    cli.positional(arguments.output, "file", "the .png to write");
    cli.option("--camera", arguments.camera, "a camera the model names");
    cli.option("--quality", arguments.quality, "Low or High");
    cli.option("--pose", arguments.pose, "0 (silent) to 1 (loudest)");
    cli.option("--frames", arguments.frames, "how many frames to time");
    cli.option("--width", arguments.width, "in pixels");
    cli.option("--height", arguments.height, "in pixels");
    cli.flag("--moving", arguments.moving, "sweep the pose while timing");

    if (auto code = cli.exitCodeFor(cli.parse(argc, argv)))
        return *code;

    if (arguments.output.empty())
        return fail("no file to write");

    return takeSnapshot(arguments);
}
