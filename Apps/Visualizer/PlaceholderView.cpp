#include "PlaceholderView.h"

#include <algorithm>

namespace ShaderVST
{
using namespace eacp::GPU;

namespace
{
struct ScreenVertex
{
    float position[2];
};

constexpr ScreenVertex screenQuad[] = {
    {{-1.f, -1.f}},
    {{1.f, -1.f}},
    {{-1.f, 1.f}},
    {{-1.f, 1.f}},
    {{1.f, -1.f}},
    {{1.f, 1.f}},
};
} // namespace

struct PlaceholderView::Shader final : ShaderProgram
{
    Shader() { compile(); }

    void define() override
    {
        auto position = vertexInput(&ScreenVertex::position);
        auto place = varying(position);
        setPosition(float4(position, 0.f, 1.f));

        auto x = place.x() * aspectRatio;
        auto y = place.y();
        auto distance = sqrt(x * x + y * y);

        auto ripple = 0.5f + 0.5f * sin(distance * 14.f - time * 2.f);
        auto drift = 0.5f + 0.5f * sin(x * 2.f + y * 3.f + time * 0.7f);
        auto glow = 1.f / (1.f + distance * distance * 3.f);

        auto red = glow * (0.15f + 0.65f * drift * ripple);
        auto green = glow * (0.1f + 0.45f * ripple);
        auto blue = glow * (0.35f + 0.6f * (1.f - drift));

        setFragment(float4(red, green, blue, 1.f));
    }

    Uniform<Float> time;
    Uniform<Float> aspectRatio;

    EACP_SHADER(time, aspectRatio)
};

PlaceholderView::PlaceholderView()
{
    setSampleCount(1);
}

PlaceholderView::~PlaceholderView() = default;

void PlaceholderView::start()
{
    setContinuous(true);
}

void PlaceholderView::stop()
{
    setContinuous(false);
}

void PlaceholderView::deviceRestored()
{
    shader.reset();
}

void PlaceholderView::update(eacp::Threads::FrameTime frameTime)
{
    elapsedSeconds += static_cast<float>(frameTime.delta);
}

void PlaceholderView::render(Frame& frame)
{
    if (!frame.isValid())
        return;

    if (shader == nullptr)
    {
        shader = std::make_unique<Shader>();
        shader->setVertices(screenQuad);

        auto pipeline = RenderPipelineDescriptor {};
        pipeline.sampleCount = sampleCount();
        shader->prepare(pipeline);
    }

    auto size = frame.pixelSize();
    shader->time = elapsedSeconds;
    shader->aspectRatio = size.x / std::max(size.y, 1.f);

    auto pass = frame.beginPass();
    pass.draw(*shader);
}

} // namespace ShaderVST
