#pragma once

#include "VisualizerPlugin.h"

namespace ShaderVST
{

// The visualization, with a panel of controls over it that hides when the mouse rests.
// A click on the picture or the H key hides and shows the panel, and the left and right
// arrows change the scene. While the plugin records, an indicator with a Stop button stays
// over the picture of every open editor, and the recording goes on when they close. A card
// tells that it was saved, and the panel opens a list of all recordings. Both export
// movies, with the settings that are chosen on a page over the picture.
class VisualizerEditor final : public MakeASound::Editor
{
public:
    explicit VisualizerEditor(VisualizerPlugin& pluginToUse);
    ~VisualizerEditor() override;

    // A ComponentHost, or a message when there is no GPU.
    eacp::Graphics::View& view() override;

    MakeASound::EditorSize initialSize() const override { return {960, 600}; }
    MakeASound::EditorConstraints constraints() const override;

    void onAttached() override;
    void onRemoved() override;

private:
    struct Content;
    struct Page;

    VisualizerPlugin& plugin;
    MakeASound::OwningPointer<Page> page;
    MakeASound::OwningPointer<eacp::Graphics::View> fallback;
};

} // namespace ShaderVST
