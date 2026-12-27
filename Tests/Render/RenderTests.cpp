#include "../Common/ModelledScenes.h"

#include <Snapshot/HeadlessRenderer.h>

#include <ShaderVST/Render/ShaderHelpers.h>
#include <ShaderVST/Scenes/Registry.h>

#include <eacp/Core/Utils/Time.h>

#include <NanoTest/NanoTest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <set>
#include <string>
#include <vector>

using namespace nano;
using namespace ShaderVST;
using namespace eacp::GPU;

namespace
{
constexpr auto numTestBands = 32;
constexpr auto pictureWidth = 320;
constexpr auto pictureHeight = 180;

bool canDraw()
{
    auto& device = Device::shared();
    return device.isValid() && device.supportsReadback();
}

float getBrightest(const eacp::Graphics::Image& image)
{
    auto brightest = 0.f;

    for (auto y = 0; y < image.height(); ++y)
        for (auto x = 0; x < image.width(); ++x)
        {
            auto pixel = image.at(x, y);
            brightest = std::max({brightest, pixel.r, pixel.g, pixel.b});
        }

    return brightest;
}

float getLargestDifference(const eacp::Graphics::Image& first,
                           const eacp::Graphics::Image& second)
{
    auto largest = 0.f;

    for (auto y = 0; y < first.height(); ++y)
        for (auto x = 0; x < first.width(); ++x)
        {
            auto a = first.at(x, y);
            auto b = second.at(x, y);
            largest = std::max({largest,
                                std::abs(a.r - b.r),
                                std::abs(a.g - b.g),
                                std::abs(a.b - b.b)});
        }

    return largest;
}

bool isFiniteHalf(std::uint16_t bits)
{
    constexpr auto exponent = 0x7c00;
    return (bits & exponent) != exponent;
}

bool isFinite(const Texture& halfFloats)
{
    auto numValues = static_cast<std::size_t>(halfFloats.width())
                     * static_cast<std::size_t>(halfFloats.height()) * 4;
    auto values = std::vector<std::uint16_t>(numValues, 0x7c00);
    halfFloats.read(values.data());
    return std::all_of(values.begin(), values.end(), isFiniteHalf);
}

std::vector<float> readFloats(const Buffer& buffer)
{
    auto values =
        std::vector<float>(static_cast<std::size_t>(buffer.size()) / sizeof(float));
    buffer.read(values.data(), buffer.size());
    return values;
}

void checkControls(std::span<const Control> controls)
{
    auto ids = std::set<std::string_view> {};

    for (auto& control: controls)
    {
        check(!control.id.empty() && !control.name.empty());
        check(ids.insert(control.id).second);
        check(control.min < control.max);
        check(control.clamp(control.defaultValue) == control.defaultValue);
        check(control.skew > 0.f);
        check((control.kind == ControlKind::Choice) == !control.choices.empty());
    }
}

struct LoudestBandProgram final : BandShader<ComputeProgram>
{
    LoudestBandProgram() { compile(); }

    void define() override
    {
        auto bar = threadId();
        auto from = toFloat(bar) / numBars;
        write(loudest,
              bar,
              sampleLoudestBand(bands, from, from + 1.f / numBars, numTestBands));
    }

    Uniform<InputBuffer> bands;
    Uniform<OutputBuffer> loudest;
    Uniform<Float> numBars;

    EACP_SHADER(bands, loudest, numBars)
};

// Records its own pass, as a scene with another library's renderer does.
struct WholePictureScene final : Scene
{
    void prepare(Device&, const Analyzer&, const SceneTarget& target) override
    {
        check(target.sampleCount == 1);
    }

    void render(Frame& frame, const Texture& target, const SceneFrame&) override
    {
        auto pass = frame.beginPass(target, {.clearColor = {0.f, 1.f, 0.f, 1.f}});
    }
};

const SceneInfo wholePicture = {.id = "whole",
                                .name = "Whole",
                                .category = "Test",
                                .controls = {},
                                .create = makeScene<WholePictureScene>,
                                .target = {.multisampled = false}};

// Loads for a while, as a scene with a model does.
struct LoadingScene final : Scene
{
    void prepare(Device&, const Analyzer&, const SceneTarget&) override {}
    bool isReady() const override { return loading.expired(); }

    void render(Frame& frame, const Texture& target, const SceneFrame&) override
    {
        auto green = isReady() ? 1.f : 0.f;
        auto pass = frame.beginPass(target, {.clearColor = {0.f, green, 0.f, 1.f}});
    }

    eacp::Time::Deadline loading {eacp::Time::MS {500}};
};

const SceneInfo loadingPicture = {.id = "loading",
                                  .name = "Loading",
                                  .category = "Test",
                                  .controls = {},
                                  .create = makeScene<LoadingScene>,
                                  .target = {.multisampled = false}};
} // namespace

auto tRegistry = test("Registry/hasUniqueIdsAndValidControls") = []
{
    auto ids = std::set<std::string_view> {};
    auto names = std::set<std::string_view> {};
    check(!getScenes().empty());

    for (auto* scene: getScenes())
    {
        check(!scene->id.empty() && !scene->category.empty());
        check(ids.insert(scene->id).second);
        check(names.insert(scene->name).second);
        check(findScene(scene->id) == scene);
        check(scene->create != nullptr);
        check(!scene->controls.empty());
        checkControls(scene->controls);

        for (auto& control: scene->controls)
        {
            check(findControl(Look::getControls(), control.id) < 0);
            check(findControl(Analysis::getControls(), control.id) < 0);
        }
    }

    check(findScene("missing") == nullptr);
};

auto tSharedControls = test("SharedControls/areValidAndHaveIdsOfTheirOwn") = []
{
    checkControls(Look::getControls());
    checkControls(Analysis::getControls());

    for (auto& control: Look::getControls())
        check(findControl(Analysis::getControls(), control.id) < 0);
};

auto tPalettes = test("Palettes/haveUniqueIdsAndVisibleColours") = []
{
    auto ids = std::set<std::string_view> {};
    check(getPalettes().size() >= 8);

    for (auto& palette: getPalettes())
    {
        check(ids.insert(palette.id).second);
        check(findPalette(palette.id) == &palette);

        for (auto position: {0.f, 0.3f, 0.5f, 0.8f, 1.f})
        {
            auto colour = palette.getColour(position);
            check(std::max({colour.red, colour.green, colour.blue}) > 0.2f);
        }
    }

    check(findPalette("missing") == nullptr);
};

auto tLoudness = test("Loudness/separatesLowFromHigh") = []
{
    auto getLoudnessAt = [](double frequency)
    {
        auto samples = std::vector<float>(48000);

        for (auto index = std::size_t {0}; index < samples.size(); ++index)
            samples[index] =
                0.5f
                * static_cast<float>(std::sin(
                    6.283185307 * frequency * static_cast<double>(index) / 48000.0));

        auto follower = LoudnessFollower {};
        follower.addSamples({samples.data(), static_cast<int>(samples.size())},
                            48000.0);
        return follower.getLoudness();
    };

    auto bass = getLoudnessAt(60.0);
    auto treble = getLoudnessAt(9000.0);
    check(bass.low > 0.6f && bass.low > bass.high + 0.3f);
    check(treble.high > 0.6f && treble.high > treble.low + 0.3f);
    check(LoudnessFollower {}.getLoudness().all == 0.f);
};

auto tStereoLoudness = test("Loudness/hearsBothChannelsInOppositePhase") = []
{
    auto left = std::vector<float>(4800);

    for (auto index = std::size_t {0}; index < left.size(); ++index)
        left[index] = 0.5f * std::sin(0.13f * static_cast<float>(index));

    auto right = left;

    for (auto& sample: right)
        sample = -sample;

    auto toChannel = [](const std::vector<float>& samples)
    {
        return MakeASound::ConstChannel {samples.data(),
                                         static_cast<int>(samples.size())};
    };

    auto mono = LoudnessFollower {};
    auto stereo = LoudnessFollower {};
    mono.addSamples(toChannel(left), 48000.0);
    stereo.addSamples(toChannel(left), toChannel(right), 48000.0);
    check(mono.getLoudness().mid > 0.5f);
    check(stereo.getLoudness().mid == mono.getLoudness().mid);
};

auto tChannelLoudness = test("Loudness/keepsTheChannelsApart") = []
{
    auto tone = std::vector<float>(4800);
    auto silence = std::vector<float>(tone.size());

    for (auto index = std::size_t {0}; index < tone.size(); ++index)
        tone[index] = 0.3f * std::sin(0.13f * static_cast<float>(index));

    auto toChannel = [](const std::vector<float>& samples)
    {
        return MakeASound::ConstChannel {samples.data(),
                                         static_cast<int>(samples.size())};
    };

    auto getLoudnessOf =
        [&](const std::vector<float>& left, const std::vector<float>& right)
    {
        auto follower = LoudnessFollower {};
        follower.addSamples(toChannel(left), toChannel(right), 48000.0);
        return follower.getLoudness();
    };

    auto hardLeft = getLoudnessOf(tone, silence);
    check(hardLeft.left > 0.5f && hardLeft.left < 1.f);
    check(hardLeft.right == 0.f);

    auto hardRight = getLoudnessOf(silence, tone);
    check(hardRight.right == hardLeft.left);
    check(hardRight.left == 0.f);

    auto mono = LoudnessFollower {};
    mono.addSamples(toChannel(tone), 48000.0);
    check(mono.getLoudness().left == mono.getLoudness().all);
    check(mono.getLoudness().right == mono.getLoudness().all);
};

auto tStereo = test("Render/theAnalyzerHearsBothChannels") = []
{
    if (!canDraw())
        return;

    auto renderer = HeadlessRenderer {wholePicture, 32, 32};
    renderer.playMusic(0.7);

    auto& analyzer = renderer.getRenderer()->getAnalyzer();
    auto levels = readFloats(analyzer.getStereoLevels());
    auto numBands = levels.size() / 2;
    auto widest = 0.f;

    for (auto band = std::size_t {0}; band < numBands; ++band)
        widest = std::max(widest, std::abs(levels[band] - levels[numBands + band]));

    check(widest > 0.05f);
};

auto tSensitivity = test("Render/theAnalysisControlsReachTheAnalyzer") = []
{
    if (!canDraw())
        return;

    auto getMeanLevel = [](float sensitivity)
    {
        auto renderer = HeadlessRenderer {wholePicture, 32, 32};
        renderer.analysis.set("sensitivity", sensitivity);
        renderer.playMusic(0.7);
        return readFloats(
            renderer.getRenderer()->getAnalyzer().getEnergies())[Energy::all];
    };

    auto quiet = getMeanLevel(-12.f);
    auto normal = getMeanLevel(0.f);
    auto loud = getMeanLevel(12.f);
    check(quiet < normal && normal < loud);
    check(normal > 0.2f && normal < 0.8f);

    auto renderer = HeadlessRenderer {wholePicture, 32, 32};
    auto apply = [&](std::string_view id, float value)
    {
        renderer.analysis.set(id, value);
        renderer.drawAgain();
        return renderer.getRenderer()->getAnalyzer().getOptions();
    };

    auto isNear = [](double a, double b) { return std::abs(a - b) < 0.0001; };
    check(isNear(apply("attack", 50.f).attackSeconds, 0.05));
    check(isNear(apply("release", 500.f).releaseSeconds, 0.5));
    check(isNear(apply("tilt", 3.f).tiltDecibelsPerOctave, 3.0));
    check(isNear(apply("peakHold", 2.f).peakHoldSeconds, 2.0));

    auto narrow = apply("range", 40.f);
    check(isNear(narrow.maxDecibels - narrow.minDecibels, 40.0));
};

auto tLoudestBand = test("ShaderHelpers/loudestBandCoversTheWholeRange") = []
{
    if (!canDraw())
        return;

    constexpr auto numBars = 4;
    auto levels = std::array<float, numTestBands> {};
    levels[1] = 0.7f;
    levels[14] = 0.9f;
    levels[31] = 0.4f;

    auto& device = Device::shared();
    auto bands =
        device.makeBuffer(levels.data(), sizeof(levels), BufferUsage::Storage);
    auto loudest = device.makeBuffer(numBars * std::int64_t {sizeof(float)});

    auto program = LoudestBandProgram {};
    program.bands = bands;
    program.loudest = loudest;
    program.numBars = static_cast<float>(numBars);
    program.prepare(device);

    auto commands = device.makeCommandBuffer();
    commands.beginCompute().dispatch(program, numBars);
    commands.commit();

    auto bars = std::array<float, numBars> {};
    loudest.read(bars.data(), sizeof(bars));

    check(std::abs(bars[0] - 0.7f) < 0.001f);
    check(std::abs(bars[1] - 0.9f) < 0.001f);
    check(bars[2] < 0.001f);
    check(std::abs(bars[3] - 0.4f) < 0.001f);
};

auto tScenes = test("Render/everySceneShowsSound") = []
{
    if (!canDraw())
        return;

    // Mesa on Apple's GPU rounds a few pixels differently from one draw to the next.
    constexpr auto mostRounding = 2.5f / 255.f;

    for (auto* scene: getScenes())
    {
        auto id = std::string {scene->id};

        if (isModelled(id) && leavesOut(id))
            continue;

        auto renderer = HeadlessRenderer {*scene, pictureWidth, pictureHeight};
        renderer.look.set("grain", 0.f);
        auto image = renderer.playMusic(0.7);
        auto brightest = getBrightest(image);
        auto difference = getLargestDifference(renderer.drawAgain(), image);

        check(image.width() == pictureWidth && image.height() == pictureHeight, id);
        check(brightest > 0.2f, id + " is at most " + std::to_string(brightest));
        check(isFinite(*renderer.getRenderer()->getSceneTexture()), id);
        check(difference <= mostRounding,
              id + " drawn again is off by " + std::to_string(difference));
    }
};

auto tExtremes = test("Render/everySceneSurvivesItsControlsAtTheirEnds") = []
{
    if (!canDraw())
        return;

    for (auto* scene: getScenes())
    {
        if (isModelled(scene->id) && leavesOut(scene->id))
            continue;

        auto renderer = HeadlessRenderer {*scene, pictureWidth, pictureHeight};

        for (auto isHighest: {false, true})
        {
            for (auto& control: scene->controls)
                renderer.controls.set(control.id,
                                      isHighest ? control.max : control.min);

            renderer.playMusic(0.4);
            check(isFinite(*renderer.getRenderer()->getSceneTexture()),
                  std::string {scene->id});
        }
    }
};

auto tPaletteChange = test("Render/thePaletteChangesThePicture") = []
{
    if (!canDraw())
        return;

    auto renderer = HeadlessRenderer {*getScenes()[0], pictureWidth, pictureHeight};
    auto image = renderer.playMusic(0.7);
    renderer.palette = findPalette("gold");
    check(renderer.drawAgain() != image);
};

auto tLoading = test("Render/aSceneFadesInOnceItHasLoaded") = []
{
    if (!canDraw())
        return;

    auto renderer = HeadlessRenderer {loadingPicture, 64, 64};
    check(renderer.drawAgain().at(32, 32).g < 0.01f);
    check(!renderer.getRenderer()->isSceneReady());

    auto first = renderer.playSilence(1.0 / 60.0).at(32, 32);
    check(renderer.getRenderer()->isSceneReady());
    check(first.g < 0.25f);
    check(renderer.playSilence(0.7).at(32, 32).g > 0.5f);
};

auto tWholePicture = test("Render/aSceneCanRecordTheWholePicture") = []
{
    if (!canDraw())
        return;

    auto renderer = HeadlessRenderer {wholePicture, 64, 64};
    auto pixel = renderer.playSilence(0.7).at(32, 32);
    check(pixel.g > 0.5f && pixel.r < pixel.g * 0.5f);
};
