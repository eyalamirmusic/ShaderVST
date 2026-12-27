#include "VisualizerEditor.h"

#include "PlaceholderView.h"

#include <MakeASound/Plugin/UI/ResizeGrip.h>

#include <optional>

namespace ShaderVST
{
using namespace MakeASound;
using namespace eacp::Graphics;

struct VisualizerEditor::Page final : View
{
    explicit Page(VisualizerEditor& editorToUse)
        : editor(editorToUse)
    {
        setHandlesMouseEvents(true);
        setGrabsFocusOnMouseDown(true);

        picture.setIgnoresMouseEvents(true);
        addSubview(picture);
    }

    void start()
    {
        picture.start();

        if (ResizeGrip::isWantedBy(editor))
        {
            grip.emplace(editor);
            addSubview(*grip);
            resized();
        }
    }

    void stop()
    {
        picture.stop();
        grip.reset();
    }

    void resized() override
    {
        auto bounds = getLocalBounds();
        picture.setBounds(bounds);

        if (grip)
            grip->setBounds(ResizeGrip::cornerOf(bounds));
    }

    void keyDown(const KeyEvent& event) override
    {
        if (!editor.forwardUnhandledKey(event))
            passKeyOn();
    }

    void keyUp(const KeyEvent& event) override
    {
        if (!editor.forwardUnhandledKey(event))
            passKeyOn();
    }

    VisualizerEditor& editor;
    PlaceholderView picture;
    std::optional<ResizeGrip> grip;
};

VisualizerEditor::VisualizerEditor(VisualizerPlugin&) {}

VisualizerEditor::~VisualizerEditor() = default;

View& VisualizerEditor::view()
{
    if (page == nullptr)
        page = EA::makeOwned<Page>(*this);

    return *page;
}

EditorConstraints VisualizerEditor::constraints() const
{
    return {.resizable = true, .minimum = {480, 300}, .maximum = {8192, 8192}};
}

void VisualizerEditor::onAttached()
{
    view();
    page->start();
}

void VisualizerEditor::onRemoved()
{
    if (page != nullptr)
        page->stop();
}

} // namespace ShaderVST
