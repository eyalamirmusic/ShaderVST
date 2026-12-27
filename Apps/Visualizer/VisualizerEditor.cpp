#include "VisualizerEditor.h"

#include "ControlPanel.h"
#include "FallbackMessage.h"
#include "VisualizerView.h"

#include <MakeASound/Plugin/UI/ResizeGrip.h>

#include <algorithm>
#include <optional>

namespace ShaderVST
{
using MakeASound::EditorConstraints;
using MakeASound::ResizeGrip;
namespace Graphics = eacp::Graphics;
namespace UI = eacp::UI;

namespace
{
constexpr auto idleSeconds = 4.0;
constexpr auto slideSeconds = 0.18f;
constexpr auto margin = 10.f;
constexpr auto widestPanel = 1040.f;

// Of the window's height.
constexpr auto tallestPanel = 0.55f;

// The palette's middle colour, light enough to read against the panel.
Graphics::Color getAccent(const Palette& palette)
{
    auto colour = Graphics::Color::fromRGB(palette.stops[2]);
    auto brightest = std::max({colour.r, colour.g, colour.b, 0.01f});
    auto lift = std::max(0.85f / brightest, 1.f);

    return {colour.r * lift, colour.g * lift, colour.b * lift};
}

UI::Theme makeTheme(const Palette& palette)
{
    using namespace UI;

    auto accent = getAccent(palette);
    auto theme = Theme {};

    // Clear, for the knobs to scroll over the panel. The picture covers the window.
    theme.set(ThemeKeys::background, {0.f, 0.f, 0.f, 0.f});
    theme.set(ThemeKeys::panel, {0.105f, 0.11f, 0.13f});
    theme.set(ThemeKeys::outline, {1.f, 1.f, 1.f, 0.12f});
    theme.set(ThemeKeys::text, {0.9f, 0.91f, 0.94f});
    theme.set(ThemeKeys::dimText, {0.62f, 0.64f, 0.7f});
    theme.set(ThemeKeys::accent, accent);
    theme.set(ThemeKeys::accentDim, {accent.r, accent.g, accent.b, 0.3f});
    theme.set(ThemeKeys::font, {defaultUIFontFamily(), 12.f});

    return theme;
}

bool isShortcut(const UI::KeyEvent& event)
{
    auto& modifiers = event.modifiers;
    return !modifiers.control && !modifiers.alt && !modifiers.command;
}
} // namespace

// The picture, and the panel that slides over its bottom edge.
struct VisualizerEditor::Content final : UI::Component
{
    explicit Content(VisualizerPlugin& plugin)
        : params(plugin.params)
        , edits(plugin)
        , picture(plugin.audioTap, params)
        , panel(params, edits)
    {
        setInterceptsMouseClicks(true);
        setWantsKeyboardFocus(true);
        addChildren({picture, panel});

        picture.onTick = [this](double seconds) { tick(seconds); };
        panel.onHide = [this] { hidePanel(); };
    }

    void tick(double seconds)
    {
        if (shownPalette != &params.getPalette())
            showPalette();

        if (panel.refresh())
            placePanel();

        idleFor += seconds;

        if (panel.isInUse() || (pointer && panel.getBounds().contains(*pointer)))
            idleFor = 0.0;

        auto isOpen = isPanelWanted && idleFor < idleSeconds;
        slidePanel(isOpen ? 1.f : 0.f, static_cast<float>(seconds));
    }

    void slidePanel(float target, float seconds)
    {
        if (openness == target)
            return;

        auto step = seconds / slideSeconds;
        openness += std::clamp(target - openness, -step, step);
        panel.setVisible(openness > 0.f);
        placePanel();
    }

    void placePanel()
    {
        auto area = getLocalBounds();

        if (area.isEmpty())
            return;

        auto width = std::min(area.w - 2.f * margin, widestPanel);
        auto height = panel.getHeightFor(width, area.h * tallestPanel);
        auto eased = openness * openness * (3.f - 2.f * openness);

        panel.setBounds({(area.w - width) * 0.5f,
                         area.h - (height + margin) * eased,
                         width,
                         height});
    }

    void showPalette()
    {
        shownPalette = &params.getPalette();
        getHost()->setTheme(makeTheme(*shownPalette));
    }

    void pointerMoved(UI::Point position)
    {
        pointer = position;
        idleFor = 0.0;
    }

    void pointerLeft() { pointer.reset(); }

    void showPanel()
    {
        isPanelWanted = true;
        idleFor = 0.0;
    }

    void hidePanel()
    {
        isPanelWanted = false;
        giveAwayKeyboardFocus();
    }

    void togglePanel()
    {
        if (isPanelWanted && idleFor < idleSeconds)
            hidePanel();
        else
            showPanel();
    }

    void resized() override
    {
        picture.setBounds(getLocalBounds());
        placePanel();
    }

    void mouseDown(const UI::MouseEvent& event) override
    {
        if (event.button == Graphics::MouseButton::Left)
            isPanelWanted ? hidePanel() : showPanel();
    }

    bool keyDown(const UI::KeyEvent& event) override
    {
        if (isShortcut(event))
        {
            switch (event.keyCode)
            {
                case UI::KeyCode::LeftArrow:
                    panel.stepScene(-1);
                    return true;
                case UI::KeyCode::RightArrow:
                    panel.stepScene(1);
                    return true;
                case UI::KeyCode::H:
                    if (!event.isRepeat)
                        togglePanel();
                    return true;
                default:
                    break;
            }
        }

        return passToHost(event);
    }

    bool keyUp(const UI::KeyEvent& event) override { return passToHost(event); }

    bool passToHost(const UI::KeyEvent& event)
    {
        return event.keyCode != UI::KeyCode::Tab && onUnhandledKey(event);
    }

    std::function<bool(const UI::KeyEvent&)> onUnhandledKey = [](const UI::KeyEvent&)
    { return false; };

    VisualizerParams& params;
    ParameterEdits edits;
    VisualizerView picture;
    ControlPanel panel;

    const Palette* shownPalette = nullptr;

    // Empty while the mouse is elsewhere.
    std::optional<UI::Point> pointer;
    double idleFor = 0.0;
    float openness = 1.f;
    bool isPanelWanted = true;
};

struct VisualizerEditor::Page final : UI::ComponentHost
{
    explicit Page(VisualizerEditor& editorToUse)
        : editor(editorToUse)
        , content(editorToUse.plugin)
    {
        content.onUnhandledKey = [this](const UI::KeyEvent& event)
        { return editor.forwardUnhandledKey(event); };

        setRootComponent(content);
        content.showPalette();
    }

    void start()
    {
        content.showPanel();
        content.picture.start();

        if (ResizeGrip::isWantedBy(editor))
        {
            grip.emplace(editor);
            addSubview(*grip);
            placeGrip();
        }
    }

    void stop()
    {
        content.picture.stop();

        if (grip)
            removeSubview(*grip);

        grip.reset();
    }

    void placeGrip()
    {
        if (grip)
            grip->setBounds(ResizeGrip::cornerOf(getLocalBounds()));
    }

    void resized() override
    {
        ComponentHost::resized();
        placeGrip();
    }

    void mouseMoved(const Graphics::MouseEvent& event) override
    {
        content.pointerMoved(event.pos);
        ComponentHost::mouseMoved(event);
    }

    void mouseDragged(const Graphics::MouseEvent& event) override
    {
        content.pointerMoved(event.pos);
        ComponentHost::mouseDragged(event);
    }

    void mouseExited(const Graphics::MouseEvent& event) override
    {
        content.pointerLeft();
        ComponentHost::mouseExited(event);
    }

    VisualizerEditor& editor;
    Content content;
    std::optional<ResizeGrip> grip;
};

VisualizerEditor::VisualizerEditor(VisualizerPlugin& pluginToUse)
    : plugin(pluginToUse)
{
}

VisualizerEditor::~VisualizerEditor() = default;

Graphics::View& VisualizerEditor::view()
{
    if (page == nullptr && fallback == nullptr)
    {
        if (eacp::GPU::Device::shared().isValid())
            page = EA::makeOwned<Page>(*this);
        else
            fallback = makeFallbackMessage();
    }

    if (page != nullptr)
        return *page;

    return *fallback;
}

EditorConstraints VisualizerEditor::constraints() const
{
    return {.resizable = true, .minimum = {480, 300}, .maximum = {8192, 8192}};
}

void VisualizerEditor::onAttached()
{
    view();

    if (page != nullptr)
        page->start();
}

void VisualizerEditor::onRemoved()
{
    if (page != nullptr)
        page->stop();
}

} // namespace ShaderVST
