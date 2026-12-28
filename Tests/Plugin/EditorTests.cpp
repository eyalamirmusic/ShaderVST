#include <Visualizer/ArcKnob.h>
#include <Visualizer/ControlPanel.h>
#include <Visualizer/VisualizerPlugin.h>

#include <eacp/UI/UI.h>

#include <NanoTest/NanoTest.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <optional>

using namespace nano;
using namespace ShaderVST;

namespace
{
constexpr auto sampleRate = 48000.0;
constexpr auto framesPerSecond = 60;
constexpr auto samplesPerFrame = 800;
constexpr auto twoPi = 6.283185307179586;

void prepare(VisualizerPlugin& plugin)
{
    auto spec = MakeASound::ProcessSpec {};
    spec.sampleRate = sampleRate;
    plugin.prepare(spec);
}

bool canDraw()
{
    auto& device = eacp::GPU::Device::shared();
    return device.isValid() && device.supportsReadback();
}

// A chord with a beat, different on the two sides.
struct Music
{
    void play(VisualizerPlugin& plugin)
    {
        for (auto n = 0; n < samplesPerFrame; ++n, ++time)
        {
            auto seconds = static_cast<double>(time) / sampleRate;
            auto beat = std::exp(-8.0 * std::fmod(seconds, 0.5));

            for (auto side = 0; side < 2; ++side)
            {
                auto sample = 0.5 * beat * std::sin(twoPi * 55.0 * seconds);

                for (auto partial = 1; partial <= 14; ++partial)
                    sample += 0.16 / partial
                              * std::sin(twoPi * (220.0 + 3.0 * side) * partial
                                         * partial * seconds);

                audio[side][n] = static_cast<float>(sample);
            }
        }

        auto context = MakeASound::ProcessContext {};
        context.prepare(plugin.getBusLayout());
        auto* channels = audio.getChannelPointers();
        context.inputs[0].referTo(channels, 2, samplesPerFrame, 0);
        context.outputs[0].referTo(channels, 2, samplesPerFrame, 0);
        plugin.process(context);
    }

    MakeASound::Buffer audio {2, samplesPerFrame};
    std::int64_t time = 0;
};

struct RecordedEdits final : MakeASound::HostEditListener
{
    void beginParameterEdit(int index) noexcept override
    {
        indices.push_back(index);
        ++numOpen;
    }

    void performParameterEdit(int, float normalized) noexcept override
    {
        ++numPerformed;
        lastValue = normalized;
    }

    void endParameterEdit(int) noexcept override { --numOpen; }

    std::vector<int> indices;
    int numPerformed = 0;
    int numOpen = 0;
    float lastValue = -1.f;
};

struct OpenEditor
{
    OpenEditor(VisualizerPlugin& plugin, float width, float height)
        : editor(plugin.createEditor())
        , host(dynamic_cast<eacp::UI::ComponentHost&>(editor->view()))
    {
        host.setAnimationClockEnabled(false);
        host.setBounds({0.f, 0.f, width, height});

        // Some platforms only tell a view in a window.
        host.resized();
        editor->onAttached();
    }

    ~OpenEditor() { editor->onRemoved(); }

    void drawFrame()
    {
        host.advanceAnimations(1.0 / framesPerSecond);
        image = host.renderToImage(1.f);
    }

    eacp::UI::Component& getRoot() { return *host.getRootComponent(); }

    template <typename Widget>
    Widget* find(eacp::UI::Component& parent)
    {
        for (auto* child: parent.getChildren())
        {
            if (auto* widget = dynamic_cast<Widget*>(child))
                return widget;

            if (auto* widget = find<Widget>(*child))
                return widget;
        }

        return nullptr;
    }

    eacp::UI::Point getCentre(const eacp::UI::Component& component) const
    {
        return component.localPointToRoot(component.getLocalBounds().center());
    }

    void click(eacp::UI::Point from, eacp::UI::Point to, int clickCount = 1)
    {
        auto event = eacp::Graphics::MouseEvent {};
        event.pos = from;
        event.downPos = from;
        event.clickCount = clickCount;
        host.mouseDown(event);
        event.pos = to;
        host.mouseDragged(event);
        host.mouseUp(event);
    }

    void press(std::uint16_t keyCode)
    {
        auto event = eacp::Graphics::KeyEvent {};
        event.keyCode = keyCode;
        host.keyDown(event);
    }

    float getBrightest(float topShare = 1.f) const
    {
        auto brightest = 0.f;
        auto height =
            static_cast<int>(static_cast<float>(image.height()) * topShare);

        for (auto y = 0; y < height; ++y)
            for (auto x = 0; x < image.width(); ++x)
            {
                auto pixel = image.at(x, y);
                brightest = std::max({brightest, pixel.r, pixel.g, pixel.b});
            }

        return brightest;
    }

    // With SHADERVST_EDITOR_PICTURES set to a folder, for a look at the editor.
    void save(const std::string& name) const
    {
        if (auto* folder = std::getenv("SHADERVST_EDITOR_PICTURES"))
            image.save((std::filesystem::path {folder} / (name + ".png")).string());
    }

    MakeASound::OwningPointer<MakeASound::Editor> editor;
    eacp::UI::ComponentHost& host;
    eacp::Graphics::Image image;
};

void play(VisualizerPlugin& plugin,
          std::initializer_list<OpenEditor*> editors,
          double seconds)
{
    auto music = Music {};
    auto numFrames = static_cast<int>(std::lround(seconds * framesPerSecond));

    for (auto frame = 0; frame < numFrames; ++frame)
    {
        music.play(plugin);

        for (auto* editor: editors)
            editor->drawFrame();
    }
}

bool areAlike(const eacp::Graphics::Image& first,
              const eacp::Graphics::Image& second)
{
    if (first.width() != second.width() || first.height() != second.height())
        return false;

    for (auto y = 0; y < first.height(); ++y)
        for (auto x = 0; x < first.width(); ++x)
        {
            auto a = first.at(x, y);
            auto b = second.at(x, y);

            if (a.r != b.r || a.g != b.g || a.b != b.b)
                return false;
        }

    return true;
}
} // namespace

auto tEditorDraws = test("VisualizerEditor/drawsAPicture") = []
{
    if (!canDraw())
        return;

    auto plugin = VisualizerPlugin {};
    prepare(plugin);

    auto editor = OpenEditor {plugin, 960.f, 600.f};
    play(plugin, {&editor}, 1.5);
    editor.save("editor");

    // Above the panel.
    check(editor.getBrightest(0.7f) > 0.2f);
};

auto tSmallEditor = test("VisualizerEditor/fitsASmallWindow") = []
{
    if (!canDraw())
        return;

    auto plugin = VisualizerPlugin {};
    prepare(plugin);

    auto editor = OpenEditor {plugin, 640.f, 400.f};
    play(plugin, {&editor}, 1.0);
    editor.save("editor-small");

    check(editor.getBrightest(0.5f) > 0.2f);
};

auto tHidesPanel = test("VisualizerEditor/hidesThePanelWithAKeyAndWhenIdle") = []
{
    if (!canDraw())
        return;

    auto plugin = VisualizerPlugin {};
    auto shown = OpenEditor {plugin, 480.f, 300.f};
    auto hidden = OpenEditor {plugin, 480.f, 300.f};
    hidden.press(eacp::Graphics::KeyCode::H);

    // Silent and without grain, so the panel is the only difference.
    plugin.params.look.getParams().back().setValue(0.f);
    play(plugin, {}, 0.1);

    for (auto frame = 0; frame < framesPerSecond; ++frame)
    {
        shown.drawFrame();
        hidden.drawFrame();
    }

    check(!areAlike(shown.image, hidden.image));
    hidden.save("editor-hidden");

    for (auto frame = 0; frame < 5 * framesPerSecond; ++frame)
    {
        shown.drawFrame();
        hidden.drawFrame();
    }

    check(areAlike(shown.image, hidden.image));
};

auto tReopens = test("VisualizerEditor/opensTwiceAndAgain") = []
{
    if (!canDraw())
        return;

    auto plugin = VisualizerPlugin {};
    prepare(plugin);

    {
        auto first = OpenEditor {plugin, 480.f, 300.f};
        auto second = OpenEditor {plugin, 480.f, 300.f};
        play(plugin, {&first, &second}, 0.7);

        check(first.getBrightest(0.4f) > 0.1f);
        check(second.getBrightest(0.4f) > 0.1f);
    }

    auto again = OpenEditor {plugin, 480.f, 300.f};
    play(plugin, {&again}, 0.7);
    check(again.getBrightest(0.4f) > 0.1f);
};

auto tKnob = test("VisualizerEditor/tellsTheHostAboutAKnob") = []
{
    if (!canDraw())
        return;

    auto plugin = VisualizerPlugin {};
    auto edits = RecordedEdits {};
    plugin.setHostEditListener(&edits);

    auto editor = OpenEditor {plugin, 960.f, 600.f};
    editor.drawFrame();

    auto* knob = editor.find<ArcKnob>(editor.getRoot());
    check(knob != nullptr);

    if (knob == nullptr)
        return;

    auto& param = plugin.params.getSceneControls().getParams().front();
    auto centre = editor.getCentre(*knob);
    editor.click(centre, {centre.x, centre.y - 30.f});

    check(param.getValue() > param.defaultValue());
    check(edits.indices.size() == 1 && edits.indices[0] == param.index());
    check(edits.numPerformed > 0 && edits.numOpen == 0);
    check(edits.lastValue == param.getNormalized());

    editor.click(centre, centre, 2);
    check(param.getValue() == param.defaultValue());
    check(edits.indices.size() == 2 && edits.numOpen == 0);

    plugin.setHostEditListener(nullptr);
};

auto tRandomize = test("ControlPanel/randomizesAndResetsOnlyWhatItShows") = []
{
    auto plugin = VisualizerPlugin {};
    auto edits = ParameterEdits {plugin};
    auto panel = ControlPanel {plugin.params, edits};

    auto getValues = [](ControlParams& controls)
    {
        auto values = std::vector<float> {};
        controls.copyValuesTo(values);
        return values;
    };

    auto& scene = plugin.params.getSceneControls();
    auto sceneDefaults = getValues(scene);
    auto lookDefaults = getValues(plugin.params.look);

    panel.randomize();
    check(getValues(scene) != sceneDefaults);
    check(getValues(plugin.params.look) == lookDefaults);

    panel.reset();
    check(getValues(scene) == sceneDefaults);

    panel.show(ControlPanel::Section::Look);
    panel.randomize();
    check(getValues(scene) == sceneDefaults);
    check(getValues(plugin.params.look) != lookDefaults);
};

auto tSections = test("VisualizerEditor/showsTheLookAndTheAnalysis") = []
{
    if (!canDraw())
        return;

    auto plugin = VisualizerPlugin {};
    prepare(plugin);
    plugin.params.palette.setValue(1.f);

    auto editor = OpenEditor {plugin, 960.f, 600.f};
    play(plugin, {&editor}, 0.5);
    auto* tabs = editor.find<eacp::UI::TabBar>(editor.getRoot());
    check(tabs != nullptr);

    if (tabs == nullptr)
        return;

    auto scene = editor.image;

    for (auto tab: {1, 2})
    {
        auto position = tabs->localPointToRoot(tabs->getTabBounds(tab).center());
        editor.click(position, position);
        play(plugin, {&editor}, 0.5);
        editor.save("editor-" + tabs->getTabName(tab));
        check(tabs->getCurrentTabIndex() == tab);
        check(!areAlike(scene, editor.image));
    }
};

auto tStepsScenes = test("VisualizerEditor/stepsScenesWithTheArrows") = []
{
    if (!canDraw())
        return;

    auto plugin = VisualizerPlugin {};
    auto editor = OpenEditor {plugin, 640.f, 400.f};
    auto count = plugin.params.scene.numChoices();

    editor.press(eacp::Graphics::KeyCode::LeftArrow);
    check(plugin.params.scene.getIndex() == count - 1);
    editor.drawFrame();

    editor.press(eacp::Graphics::KeyCode::RightArrow);
    check(plugin.params.scene.getIndex() == 0);
    editor.drawFrame();
};
