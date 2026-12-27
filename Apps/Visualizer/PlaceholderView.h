#pragma once

#include <eacp/GPU/GPU.h>

#include <memory>

namespace ShaderVST
{

// One animated shader over the whole view, moving between start() and stop().
class PlaceholderView final : public eacp::GPU::GPUView
{
public:
    PlaceholderView();
    ~PlaceholderView() override;

    void start();
    void stop();

    void update(eacp::Threads::FrameTime frameTime) override;
    void render(eacp::GPU::Frame& frame) override;

private:
    struct Shader;

    void deviceRestored() override;

    std::unique_ptr<Shader> shader;
    float elapsedSeconds = 0.f;
};

} // namespace ShaderVST
