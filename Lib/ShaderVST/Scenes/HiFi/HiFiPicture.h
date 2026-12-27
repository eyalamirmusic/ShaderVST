#pragma once

#include <ShaderVST/Render/Scene.h>
#include <ShaderVST/Render/ShaderHelpers.h>

#include <optional>

namespace ShaderVST::HiFi
{
using namespace eacp::GPU;

struct PictureShader final : ShaderProgram
{
    PictureShader()
    {
        picture.sampling = {TextureFilter::Linear, TextureAddressMode::Clamp};
        compile();
    }

    void define() override
    {
        auto position = vertexInput(&ScreenVertex::position);
        auto uv = varying(getTextureCoordinates(position));
        setPosition(float4(position, 0.f, 1.f));
        setFragment(float4(sample(picture, uv).xyz(), 1.f));
    }

    Uniform<Texture2D> picture;

    EACP_SHADER(picture)
};

// What the model is drawn into, since ModelStage needs a target without a depth
// buffer. Keeps the last picture for a frame that is drawn again.
class Picture
{
public:
    Picture(Device& deviceToUse, const SceneTarget& target)
        : device(deviceToUse)
    {
        shader.setVertices(screenQuad);
        shader.prepare(target.getPipeline());
    }

    // True if the size changed, which loses the picture.
    bool resize(int width, int height)
    {
        if (texture && texture->width() == width && texture->height() == height)
            return false;

        auto descriptor = TextureDescriptor {};
        descriptor.width = width;
        descriptor.height = height;
        descriptor.format = TextureFormat::RGBA16Float;
        descriptor.renderTarget = true;
        texture.emplace(device.makeTexture(descriptor));
        return true;
    }

    const Texture& getTexture() const { return *texture; }

    void show(Frame& frame, const Texture& target)
    {
        shader.picture = *texture;

        auto pass = frame.beginPass(target, {.label = "HiFi"});
        pass.draw(shader);
    }

private:
    Device& device;
    PictureShader shader;
    std::optional<Texture> texture;
};

} // namespace ShaderVST::HiFi
