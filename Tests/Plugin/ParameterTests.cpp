#include <Visualizer/VisualizerPlugin.h>

#include <ShaderVST/Render/AnalysisControls.h>
#include <ShaderVST/Render/LookControls.h>

#include <NanoTest/NanoTest.h>

#include <set>
#include <string>

using namespace nano;
using namespace ShaderVST;

namespace
{
constexpr auto sessionContext = MakeASound::StateContext::Session;

std::string
    replaced(std::string text, const std::string& from, const std::string& to)
{
    auto found = text.find(from);
    check(found != std::string::npos);

    return found == std::string::npos ? text : text.replace(found, from.size(), to);
}

std::vector<float> getValues(const VisualizerPlugin& plugin)
{
    auto values = std::vector<float> {};

    for (auto index = 0; index < plugin.parameters().size(); ++index)
        values.push_back(plugin.parameters()[index].getValue());

    return values;
}

void moveEverything(VisualizerPlugin& plugin)
{
    for (auto index = 0; index < plugin.parameters().size(); ++index)
        plugin.parameters()[index].setNormalized(
            0.1f + 0.8f * static_cast<float>(index % 7) / 6.f);
}
} // namespace

auto tUnique = test("VisualizerParams/haveIdsOfTheirOwn") = []
{
    auto plugin = VisualizerPlugin {};
    auto& parameters = plugin.parameters();
    auto ids = std::set<std::string> {};
    auto hostIds = std::set<std::uint32_t> {};

    for (auto index = 0; index < parameters.size(); ++index)
    {
        ids.insert(parameters.entry(index).id);
        hostIds.insert(parameters.entry(index).hostId);
    }

    check(static_cast<int>(ids.size()) == parameters.size());
    check(static_cast<int>(hostIds.size()) == parameters.size());
    check(parameters.identityProblems().empty());
};

// Sessions and automation hold these. A failure means they would break: fix the id, not
// the test.
auto tStable = test("VisualizerParams/keepTheirIds") = []
{
    auto plugin = VisualizerPlugin {};
    auto& parameters = plugin.parameters();
    auto has = [&](const std::string& id) { return parameters.indexOf(id) >= 0; };

    for (auto* id: {"scene",
                    "palette",
                    "look.bloom",
                    "look.exposure",
                    "analysis.sensitivity",
                    "analysis.release",
                    "spectrum.bars",
                    "spectrum.style"})
        check(has(id));

    for (auto* scene: getScenes())
        for (auto& control: scene->controls)
            check(has(std::string {scene->id} + "." + std::string {control.id}));

    for (auto& control: Look::getControls())
        check(has("look." + std::string {control.id}));

    for (auto& control: Analysis::getControls())
        check(has("analysis." + std::string {control.id}));
};

auto tMatchControls = test("VisualizerParams/matchTheirControls") = []
{
    auto plugin = VisualizerPlugin {};

    for (auto& controls: plugin.params.sceneControls)
        for (auto& param: controls.getParams())
        {
            auto& control = param.getControl();
            check(param.getValue() == control.defaultValue);
            check(param.toPlain(0.f) == control.min);
            check(param.toPlain(1.f) == control.max);
            check(param.valueToText(control.max) == control.getText(control.max));

            for (auto value: {control.min, control.defaultValue, control.max})
            {
                auto returned = param.toPlain(param.toNormalized(value));
                check(std::abs(returned - value)
                      <= 0.001f * (control.max - control.min));
            }
        }
};

auto tRoundTrip = test("VisualizerState/comesBackAsItWasSaved") = []
{
    auto saved = VisualizerPlugin {};
    moveEverything(saved);
    auto document = saved.saveState(sessionContext);

    auto loaded = VisualizerPlugin {};
    loaded.loadState(document, sessionContext);

    check(getValues(loaded) == getValues(saved));
};

auto tSceneById = test("VisualizerState/namesTheSceneAndThePaletteById") = []
{
    auto plugin = VisualizerPlugin {};
    auto last = static_cast<int>(getPalettes().size()) - 1;
    plugin.params.palette.setValue(static_cast<float>(last));

    auto document = plugin.saveState(sessionContext);
    auto quoted = [](std::string_view id) { return '"' + std::string {id} + '"'; };

    check(document.find(quoted(plugin.params.getScene().id)) != std::string::npos);
    check(document.find(quoted(getPalettes()[last].id)) != std::string::npos);
};

auto tUnknown = test("VisualizerState/ignoresUnknownIds") = []
{
    auto saved = VisualizerPlugin {};
    moveEverything(saved);
    auto document = replaced(saved.saveState(sessionContext),
                             "\"palette\"",
                             "\"retired.knob\": 0.5, \"palette\"");

    auto loaded = VisualizerPlugin {};
    loaded.loadState(document, sessionContext);

    check(getValues(loaded) == getValues(saved));
};

auto tMissing = test("VisualizerState/givesAMissingIdItsDefault") = []
{
    auto saved = VisualizerPlugin {};
    moveEverything(saved);
    auto document = replaced(
        saved.saveState(sessionContext), "\"look.bloom\"", "\"look.renamed\"");

    auto loaded = VisualizerPlugin {};
    moveEverything(loaded);
    loaded.loadState(document, sessionContext);

    auto expected = getValues(saved);
    auto bloom = saved.parameters().indexOf("look.bloom");
    expected[static_cast<std::size_t>(bloom)] = Look::bloom.defaultValue;

    check(getValues(loaded) == expected);
};

auto tUnknownScene = test("VisualizerState/opensTheFirstSceneForAnUnknownOne") = []
{
    auto saved = VisualizerPlugin {};
    auto id = '"' + std::string {saved.params.getScene().id} + '"';
    auto document = replaced(saved.saveState(sessionContext), id, "\"notMadeYet\"");

    auto loaded = VisualizerPlugin {};
    loaded.loadState(document, sessionContext);

    check(loaded.params.scene.getIndex() == 0);
};
