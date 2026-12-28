#pragma once

#include <ShaderVST/Render/Scene.h>

#include <array>
#include <memory>
#include <optional>

namespace ShaderVST::Ink
{

// The fluid reaches this much further than the view, so that nothing is seen to
// happen at its edges. 1 is the size of the view.
inline constexpr auto domainScale = 1.08f;

inline constexpr auto stepSeconds = 1.f / 60.f;

inline constexpr auto linearClamp = eacp::GPU::TextureSampling {
    eacp::GPU::TextureFilter::Linear, eacp::GPU::TextureAddressMode::Clamp};

struct SimulationSettings
{
    // 0 is a line, 1 a ring and 2 the corners.
    float layout = 0.f;
    float force = 1.f;
    float swirl = 0.5f;
    float dyeAmount = 1.f;
    float fadeSeconds = 6.f;
    float softness = 0.f;
};

// An incompressible fluid that the sound pushes and dyes. Lengths are in heights of the
// view, from its centre with y up. The first row of every texture is the lowest.
class Simulation
{
public:
    Simulation(eacp::GPU::Device& device, const Analyzer& analyzer);
    ~Simulation();

    // Takes as many fixed steps as the time asks for.
    void advance(eacp::GPU::ComputePass& pass,
                 const SceneFrame& frame,
                 const SimulationSettings& settings);

    // Only after the first advance(). Red is the density, green the density times the
    // position in the palette, and blue the glow.
    const eacp::GPU::Texture& getDye() const noexcept;

    // Red and green, in heights per second.
    const eacp::GPU::Texture& getVelocity() const noexcept;

    // Since the last step, for drawing between two of them.
    float getSecondsSinceStep() const noexcept;

private:
    struct Kernels;
    using OptionalTexture = std::optional<eacp::GPU::Texture>;

    struct Size
    {
        bool operator==(const Size&) const = default;

        int width = 0;
        int height = 0;
    };

    // Drawn from the front, then written to the back.
    struct Swapped
    {
        OptionalTexture& getFront() noexcept { return textures[front]; }
        OptionalTexture& getBack() noexcept { return textures[1 - front]; }
        void swap() noexcept { front = 1 - front; }

        std::array<OptionalTexture, 2> textures;
        std::size_t front = 0;
    };

    static Size getGridSize(float aspect) noexcept;

    // Makes the texture unless it has this size already.
    const eacp::GPU::Texture& fit(OptionalTexture& texture,
                                  Size size,
                                  eacp::GPU::TextureFormat format) const;
    void start(eacp::GPU::ComputePass& pass, float aspect);
    void step(eacp::GPU::ComputePass& pass);
    void solvePressure(eacp::GPU::ComputePass& pass);

    eacp::GPU::Device& device;
    std::unique_ptr<Kernels> kernels;

    Swapped velocity;
    Swapped dye;
    OptionalTexture curl;
    OptionalTexture divergence;
    OptionalTexture pressure;
    OptionalTexture emission;

    Size grid;
    float unusedSeconds = 0.f;
    float simulatedSeconds = 0.f;
};

} // namespace ShaderVST::Ink
