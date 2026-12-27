#pragma once

#include "VisualizerPlugin.h"

namespace ShaderVST
{

class VisualizerEditor final : public MakeASound::Editor
{
public:
    explicit VisualizerEditor(VisualizerPlugin&);
    ~VisualizerEditor() override;

    eacp::Graphics::View& view() override;

    MakeASound::EditorSize initialSize() const override { return {960, 600}; }
    MakeASound::EditorConstraints constraints() const override;

    void onAttached() override;
    void onRemoved() override;

private:
    struct Page;

    MakeASound::OwningPointer<Page> page;
};

} // namespace ShaderVST
