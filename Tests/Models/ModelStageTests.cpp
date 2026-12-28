#include "../Common/ModelledScenes.h"

#include <ShaderVST/Models/ModelStage.h>
#include <ShaderVST/Models/StageAssets.h>
#include <ShaderVST/Models/StageLoading.h>
#include <ShaderVST/Models/StageVariants.h>

#include <EACPModelsRender/PbrBinding.h>

#include <eacp/Core/Threads/EventLoop.h>
#include <eacp/GPU/Codegen/PackedScalars.h>

#include <NanoTest/NanoTest.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <optional>
#include <string>
#include <thread>

using namespace nano;
using namespace ShaderVST;
using EACPModels::Vec3;
using EACPModels::Vector;

namespace
{
constexpr auto pictureWidth = 320;
constexpr auto pictureHeight = 180;

bool canDraw()
{
    auto& device = eacp::GPU::Device::shared();
    return device.isValid() && device.supportsReadback();
}

using Picture = Vector<float>;

class StageShot final : public eacp::GPU::GPUView
{
public:
    explicit StageShot(ModelStage& stageToUse)
        : stage(stageToUse)
    {
        setSampleCount(1);
        setBounds({0.f, 0.f, 16.f, 16.f});

        auto descriptor = eacp::GPU::TextureDescriptor {};
        descriptor.width = pictureWidth;
        descriptor.height = pictureHeight;
        descriptor.format = eacp::GPU::TextureFormat::RGBA16Float;
        descriptor.renderTarget = true;
        light.emplace(eacp::GPU::Device::shared().makeTexture(descriptor));
    }

    void render(eacp::GPU::Frame& frame) override
    {
        // A new texture holds whatever its memory did, and an unfinished stage
        // leaves it alone.
        {
            auto nothing = eacp::Graphics::Color {0.f, 0.f, 0.f, 0.f};
            auto cleared = frame.beginPass(*light, {.clearColor = nothing});
        }

        stage.render(frame, *light);
        auto shown = frame.beginPass();
    }

    Picture take()
    {
        constexpr auto framesToSettle = 12;

        for (auto i = 0; i < framesToSettle; ++i)
            renderToImage(1.f);

        auto halves = Vector<std::uint16_t> {};
        halves.resize(pictureWidth * pictureHeight * 4);
        light->read(halves.data());

        auto picture = Picture {};

        for (auto half: halves)
            picture.add(eacp::GPU::halfToFloat(half));

        return picture;
    }

private:
    ModelStage& stage;
    std::optional<eacp::GPU::Texture> light;
};

int countChangedPixels(const Picture& a, const Picture& b)
{
    constexpr auto visible = 0.02f;
    auto changed = 0;

    for (auto i = 0; i < a.size(); i += 4)
        if (std::abs(a[i] - b[i]) > visible
            || std::abs(a[i + 1] - b[i + 1]) > visible
            || std::abs(a[i + 2] - b[i + 2]) > visible)
            ++changed;

    return changed;
}

bool isFinitePicture(const Picture& picture)
{
    return std::all_of(picture.begin(),
                       picture.end(),
                       [](float value) { return std::isfinite(value); });
}

StageLook makeSteadyLook(StageLook look)
{
    look.options.temporalAntialiasing.enabled = false;
    return look;
}

ModelStage makeHiFi()
{
    return {*importStageModel("HiFi.glb").model,
            makeSteadyLook(makeHiFiLook(StageQuality::Low))};
}

ModelStage makeKinetic()
{
    return {*importStageModel("Kinetic.glb").model,
            makeSteadyLook(makeKineticLook(StageQuality::Low))};
}

ModelStage makeNeonAlley()
{
    return {*importStageModel("NeonAlley.glb").model,
            makeSteadyLook(makeNeonAlleyLook(StageQuality::Low))};
}

std::string twoDigits(int number)
{
    return (number < 10 ? "0" : "") + std::to_string(number);
}

std::string ballName(int column, int row)
{
    return "Ball_" + twoDigits(column) + "_" + twoDigits(row);
}

void checkNoUnknownNames(const ModelStage& stage)
{
    for (const auto& name: stage.getUnknownNames())
        check(false, name);

    check(stage.getUnknownNames().empty());
}
} // namespace

auto tImports = test("StageAssets/bothModelsAreEmbedded") = []
{
    check(importStageModel("HiFi.glb").model.has_value());
    check(importStageModel("Kinetic.glb").model.has_value());
    check(!importStageModel("Missing.glb").model.has_value());
};

auto tMaterialFeatures =
    test("StageVariants/describeEachMaterialAsTheRendererDoes") = []
{
    if (!canDraw())
        return;

    for (const auto* file: {"HiFi.glb", "Kinetic.glb", "NeonAlley.glb"})
    {
        auto model = requireStageModel(file);
        auto uploaded = EACPModels::Render::GpuModel::upload(model);
        check(uploaded.materials.size() == model.materials.size());

        for (auto i = 0; i < uploaded.materials.size(); ++i)
        {
            auto drawn = EACPModels::Render::pbrFeaturesFor(
                uploaded,
                uploaded.materials[i],
                {},
                eacp::GPU::PixelFormat::RGBA16Float);
            check(getMaterialFeatures(model, model.materials[i]) == drawn,
                  std::string {file} + ": " + model.materials[i].name);
        }
    }
};

auto tHiFiNames = test("ModelStage/resolvesHiFiNames") = []
{
    if (!canDraw())
        return;

    auto stage = makeHiFi();
    check(stage.isValid());

    for (const auto* side: {"_L", "_R"})
    {
        for (const auto* part: {"Woofer", "Tweeter", "Needle", "MeterDial"})
            stage.findNode(std::string {part} + side);

        stage.findMaterial(std::string {"MeterGlow"} + side);
    }

    for (auto i = 0; i < 4; ++i)
        stage.findNode("Knob_" + std::to_string(i));

    for (auto i = 0; i < 8; ++i)
    {
        stage.findNode("Heater_" + std::to_string(i));
        stage.findMaterial("Filament_" + std::to_string(i));
    }

    stage.findNode("PowerLamp");
    stage.findMaterial("PowerLamp");

    for (const auto* light: {"Key", "Fill", "Rim", "ValveGlow"})
        stage.findLight(light);

    for (const auto* camera: {"Hero", "CloseValves", "CloseMeters"})
        stage.findCamera(camera);

    checkNoUnknownNames(stage);
};

auto tKineticNames = test("ModelStage/resolvesKineticNames") = []
{
    if (!canDraw())
        return;

    auto stage = makeKinetic();
    check(stage.isValid());

    for (auto column = 0; column < 24; ++column)
        for (auto row = 0; row < 12; ++row)
            stage.findNode(ballName(column, row));

    for (const auto* material: {"Ball",
                                "Wire",
                                "Skylight",
                                "FloorWash",
                                "Concrete",
                                "Floor",
                                "DarkMetal",
                                "Oak"})
        stage.findMaterial(material);

    for (const auto* light: {"Sun",
                             "Wash_L",
                             "Wash_R",
                             "Spot_0",
                             "Spot_1",
                             "Spot_2",
                             "Area_Skylight",
                             "Area_Wash_L",
                             "Area_Wash_R",
                             "Area_Wash_Back"})
        stage.findLight(light);

    for (const auto* camera: {"Hero", "Low", "Side"})
        stage.findCamera(camera);

    checkNoUnknownNames(stage);
};

auto tNeonAlleyNames = test("ModelStage/resolvesNeonAlleyNames") = []
{
    if (!canDraw())
        return;

    auto stage = makeNeonAlley();
    check(stage.isValid());

    for (auto sign = 0; sign < 16; ++sign)
    {
        stage.findNode("Sign_" + twoDigits(sign));
        stage.findMaterial("Neon_" + twoDigits(sign));
    }

    for (auto sign: {0, 1, 3, 5, 6, 8, 9, 10, 12, 13, 15})
        stage.findMaterial("NeonGlow_" + twoDigits(sign));

    for (auto window = 0; window < 6; ++window)
        stage.findMaterial("Window_" + std::to_string(window));

    for (auto light = 0; light < 8; ++light)
        stage.findLight("NeonLight_" + std::to_string(light));

    stage.findMaterial("StreetLamp");
    stage.findMaterial("Ground");
    stage.findNode("Fan");
    stage.findNode("Ground");
    stage.findLight("Lamp");
    stage.findLight("Moon");

    for (const auto* camera: {"Hero", "Low", "End"})
        stage.findCamera(camera);

    checkNoUnknownNames(stage);
};

auto tNeonAlleyImport =
    test("StageAssets/neonAlleyKeepsItsPackedMeshesAndTints") = []
{
    auto result = importStageModel("NeonAlley.glb");
    check(result.model.has_value());

    if (!result.model)
        return;

    const auto& bounds = result.model->bounds;
    check(bounds.minimum.z < -20.f && bounds.maximum.z > 5.f);
    check(bounds.minimum.x > -4.f && bounds.maximum.x < 4.f);

    auto numVertices = 0;
    auto numTinted = 0;
    auto isInRange = true;

    for (const auto& mesh: result.model->meshes)
        for (const auto& primitive: mesh.primitives)
            for (const auto& vertex: primitive.vertices)
            {
                const auto& tint = vertex.colour;
                ++numVertices;
                isInRange = isInRange && tint.x >= 0.f && tint.x <= 1.f
                            && tint.y >= 0.f && tint.y <= 1.f && tint.z >= 0.f
                            && tint.z <= 1.f;

                if (tint.x < 0.99f || tint.y < 0.99f || tint.z < 0.99f)
                    ++numTinted;
            }

    check(isInRange);
    check(numTinted > numVertices / 4);
};

auto tNeonAlleySigns = test("ModelStage/neonSignsLightTheAlley") = []
{
    if (!canDraw())
        return;

    auto stage = makeNeonAlley();
    stage.setView({.from = stage.findCamera("Hero"), .to = {}});
    auto shot = StageShot {stage};
    auto rest = shot.take();
    check(isFinitePicture(rest));

    stage.setEmissiveScale(stage.findMaterial("Neon_00"), 0.f);
    check(countChangedPixels(rest, shot.take()) > 50);

    stage.setEmissiveScale(stage.findMaterial("Neon_00"), 1.f);
    stage.setLightScale(stage.findLight("NeonLight_0"), 0.f);
    check(countChangedPixels(rest, shot.take()) > 500);
};

auto tUnknown = test("ModelStage/reportsUnknownNames") = []
{
    if (!canDraw())
        return;

    auto stage = makeHiFi();
    check(!stage.findNode("Woofer_X").isValid());
    check(!stage.findMaterial("Filament_9").isValid());
    check(!stage.findLight("Woofer_L").isValid());
    check(!stage.findCamera("Woofer_L").isValid());

    const auto& unknown = stage.getUnknownNames();
    check(unknown.size() == 4);
    check(unknown[0] == "node Woofer_X");
    check(unknown[1] == "material Filament_9");
};

auto tHiFiMoves = test("ModelStage/partsAndLightsChangeThePicture") = []
{
    if (!canDraw())
        return;

    auto stage = makeHiFi();
    stage.setView({.from = stage.findCamera("CloseMeters"), .to = {}});
    auto shot = StageShot {stage};
    auto rest = shot.take();
    check(isFinitePicture(rest));
    check(countChangedPixels(rest, shot.take()) == 0);

    auto needle = stage.findNode("Needle_L");
    stage.setRotation(needle, {0.f, 0.f, 1.f}, -0.8f);
    check(countChangedPixels(rest, shot.take()) > 20);

    stage.setRotation(needle, {0.f, 0.f, 1.f}, 0.f);
    check(countChangedPixels(rest, shot.take()) == 0);

    auto glow = stage.findMaterial("MeterGlow_L");
    stage.setEmissiveScale(glow, 2.f);
    check(countChangedPixels(rest, shot.take()) > 200);

    stage.setEmissiveScale(glow, 1.f);
    stage.setLightScale(stage.findLight("Key"), 0.f);
    check(countChangedPixels(rest, shot.take()) > 200);
};

auto tCameras = test("ModelStage/blendsAndOrbitsCameras") = []
{
    if (!canDraw())
        return;

    auto stage = makeHiFi();
    auto hero = stage.findCamera("Hero");
    auto valves = stage.findCamera("CloseValves");
    auto shot = StageShot {stage};

    stage.setView({.from = hero, .to = {}});
    auto fromHero = shot.take();
    stage.setView({.from = valves, .to = {}});
    auto fromValves = shot.take();

    stage.setView({.from = hero, .to = valves, .blend = 1.f});
    check(countChangedPixels(fromValves, shot.take()) < 100);

    stage.setView({.from = hero, .to = valves, .blend = 0.5f});
    check(countChangedPixels(fromHero, shot.take()) > 1000);

    stage.setView({.from = hero, .to = {}, .orbitYaw = 0.1f});
    check(countChangedPixels(fromHero, shot.take()) > 1000);
};

auto tWalls = test("ModelStage/kineticWallsFaceTheHall") = []
{
    if (!canDraw() || leavesOut("kineticWallsFaceTheHall"))
        return;

    constexpr auto quarterTurn = 1.5707963f;
    constexpr auto nearTheMiddle = 0.1f;

    // The skylight's shell, which faces outwards, shows from behind as well.
    constexpr auto partOfAWall = pictureWidth * pictureHeight / 10;

    auto twoSidedLook = makeSteadyLook(makeKineticLook(StageQuality::Low));
    twoSidedLook.twoSidedMaterials = {"Concrete"};
    auto twoSided =
        ModelStage {*importStageModel("Kinetic.glb").model, twoSidedLook};
    auto asStored = makeKinetic();
    auto twoSidedShot = StageShot {twoSided};
    auto storedShot = StageShot {asStored};

    for (auto wall = 0; wall < 4; ++wall)
    {
        auto view = StageView {.from = asStored.findCamera("Hero"),
                               .to = {},
                               .orbitYaw = quarterTurn * static_cast<float>(wall),
                               .distance = nearTheMiddle};
        twoSided.setView(view);
        asStored.setView(view);
        check(countChangedPixels(twoSidedShot.take(), storedShot.take())
              < partOfAWall);
    }
};

auto tSteps = test("ModelStage/loadsInStepsAndDrawsTheSame") = []
{
    if (!canDraw())
        return;

    struct Case
    {
        std::string file;
        StageLook look;
    };

    constexpr auto fewestSteps = 10;

    for (const auto& [file, look]:
         {Case {"HiFi.glb", makeHiFiLook(StageQuality::Low)},
          Case {"Kinetic.glb", makeKineticLook(StageQuality::Low)},
          Case {"NeonAlley.glb", makeNeonAlleyLook(StageQuality::Low)}})
    {
        if (file != "HiFi.glb" && leavesOut(file))
            continue;

        auto steadyLook = makeSteadyLook(look);
        auto model = *importStageModel(file).model;
        auto inSteps = ModelStage {model, steadyLook, ModelStage::Start::InSteps};
        auto shot = StageShot {inSteps};
        auto unfinished = shot.take();
        check(std::all_of(unfinished.begin(),
                          unfinished.end(),
                          [](float value) { return value == 0.f; }),
              file);

        auto steps = 0;

        while (inSteps.advance())
        {
            check(!inSteps.isReady(), file);
            ++steps;
            std::this_thread::sleep_for(std::chrono::milliseconds {1});
        }

        check(inSteps.isReady() && inSteps.isValid(), file);
        check(!inSteps.advance(), file);
        check(steps >= fewestSteps, file);

        auto atOnce = ModelStage {model, steadyLook};
        check(atOnce.isReady(), file);
        check(countChangedPixels(shot.take(), StageShot {atOnce}.take()) == 0, file);
    }
};

auto tUnfinished = test("ModelStage/mayGoWhileItLoads") = []
{
    if (!canDraw())
        return;

    for (auto steps: {0, 1, 2})
    {
        auto stage = ModelStage {*importStageModel("HiFi.glb").model,
                                 makeHiFiLook(StageQuality::Low),
                                 ModelStage::Start::InSteps};

        for (auto step = 0; step < steps; ++step)
            check(stage.advance());

        check(!stage.isReady());
    }
};

auto tLoading = test("StageLoading/takesStepsBetweenFramesUntilTheLast") = []
{
    auto steps = 0;
    auto loading = StageLoading {};
    check(!loading.isRunning());

    auto load = [&]
    {
        loading.start([&] { return ++steps < 3; });
        check(loading.isRunning());
        check(eacp::Threads::runEventLoopUntil([&] { return !loading.isRunning(); },
                                               eacp::Time::MS {5000}));
        loading.releaseTimer();
    };

    load();
    check(steps == 3);

    steps = 0;
    load();
    check(steps == 3);
};

auto tBalls = test("ModelStage/ballsMoveAsInstances") = []
{
    if (!canDraw())
        return;

    auto stage = makeKinetic();
    stage.setView({.from = stage.findCamera("Hero"), .to = {}});
    auto shot = StageShot {stage};
    auto rest = shot.take();
    check(isFinitePicture(rest));
    check(stage.getSceneDraws().instances >= 288);
    check(stage.getSceneDraws().draws < 60);

    auto ball = stage.findNode(ballName(12, 0));
    stage.setTranslation(ball, {0.f, 1.5f, 0.f});
    check(countChangedPixels(rest, shot.take()) > 20);

    stage.setTranslation(ball, {});
    check(countChangedPixels(rest, shot.take()) == 0);
};
