#include "InkSimulation.h"
#include "InkKernels.h"

#include <algorithm>
#include <cmath>

namespace ShaderVST::Ink
{
namespace
{
constexpr auto mostStepsPerFrame = 3;
constexpr auto pressureSweeps = 20;
constexpr auto dyePerCell = 3;

int roundToMultipleOf16(float value)
{
    return static_cast<int>(std::lround(value / 16.f)) * 16;
}
} // namespace

struct Simulation::Kernels
{
    explicit Kernels(const Analyzer& analyzer)
        : force(analyzer.getOptions().numBands)
        , divergence(analyzer.getOptions().numBands)
        , emission(analyzer.getOptions().numBands)
    {
        force.listenTo(analyzer);
        divergence.listenTo(analyzer);
        emission.listenTo(analyzer);

        startDye.prepare();
        clear.prepare();
        advectVelocity.prepare();
        curl.prepare();
        force.prepare();
        divergence.prepare();
        pressure.prepare();
        project.prepare();
        emission.prepare();
        advectDye.prepare();
    }

    StartDyeKernel startDye;
    ClearKernel clear;
    AdvectVelocityKernel advectVelocity;
    CurlKernel curl;
    ForceKernel force;
    DivergenceKernel divergence;
    PressureKernel pressure;
    ProjectKernel project;
    EmissionKernel emission;
    AdvectDyeKernel advectDye;
};

Simulation::Simulation(Device& deviceToUse, const Analyzer& analyzer)
    : device(deviceToUse)
    , kernels(std::make_unique<Kernels>(analyzer))
{
}

Simulation::~Simulation() = default;

const Texture& Simulation::getDye() const noexcept
{
    return *dye.textures[dye.front];
}

const Texture& Simulation::getVelocity() const noexcept
{
    return *velocity.textures[velocity.front];
}

float Simulation::getSecondsSinceStep() const noexcept
{
    return unusedSeconds;
}

// Close to the same number of cells at every shape.
Simulation::Size Simulation::getGridSize(float aspect) noexcept
{
    auto height = std::clamp(288.f * std::sqrt(16.f / 9.f / aspect), 256.f, 512.f);
    auto width = std::clamp(height * aspect, 128.f, 1024.f);
    return {roundToMultipleOf16(width), roundToMultipleOf16(height)};
}

const Texture&
    Simulation::fit(OptionalTexture& texture, Size size, TextureFormat format) const
{
    if (!texture || texture->width() != size.width
        || texture->height() != size.height)
        texture = device.makeTexture({.width = size.width,
                                      .height = size.height,
                                      .format = format,
                                      .computeWrite = true});

    return *texture;
}

template <typename Kernel>
static void dispatchInto(ComputePass& pass, Kernel& kernel, const Texture& target)
{
    kernel.target = target;
    kernel.size = std::array {static_cast<float>(target.width()),
                              static_cast<float>(target.height())};
    pass.dispatch(kernel, target.width(), target.height());
}

void Simulation::start(ComputePass& pass, float aspect)
{
    grid = getGridSize(aspect);
    auto dyeSize = Size {grid.width * dyePerCell, grid.height * dyePerCell};
    constexpr auto format = TextureFormat::RGBA16Float;
    dispatchInto(pass, kernels->clear, fit(velocity.getFront(), grid, format));
    dispatchInto(pass, kernels->startDye, fit(dye.getFront(), dyeSize, format));
}

void Simulation::advance(ComputePass& pass,
                         const SceneFrame& frame,
                         const SimulationSettings& settings)
{
    auto aspect = std::clamp(frame.getAspect(), 0.2f, 6.f);
    auto extent = std::array {aspect * domainScale, domainScale};

    auto setExtent = [&](auto&... kernel) { ((kernel.extent = extent), ...); };
    setExtent(kernels->startDye,
              kernels->clear,
              kernels->advectVelocity,
              kernels->curl,
              kernels->force,
              kernels->divergence,
              kernels->project,
              kernels->emission,
              kernels->advectDye);

    if (!dye.getFront())
        start(pass, aspect);

    // The flow and the dye are stretched over a new shape; only the pressure restarts.
    if (auto size = getGridSize(aspect); size != grid || !pressure)
    {
        grid = size;
        dispatchInto(
            pass, kernels->clear, fit(pressure, grid, TextureFormat::R32Float));
    }

    auto setSound = [&](auto& kernel)
    {
        kernel.layout = settings.layout;
        kernel.numJets =
            std::round(settings.layout < 0.5f ? 5.f + 5.f * aspect : 7.f);
        kernel.view = std::array {aspect, 1.f};
        kernel.ring = std::array {0.23f * std::pow(aspect, 0.75f),
                                  0.27f * std::pow(aspect, 0.25f)};
        kernel.unit = std::min(aspect, 1.f);
    };
    setSound(kernels->force);
    setSound(kernels->divergence);
    setSound(kernels->emission);

    auto strength = 0.15f + 0.85f * settings.force;
    kernels->force.force = strength;
    kernels->divergence.force = strength;
    kernels->force.swirl = settings.swirl;

    auto drag = 0.12f + settings.softness * 1.3f;
    kernels->advectVelocity.drag = std::exp(-stepSeconds * drag);
    kernels->advectVelocity.softness = settings.softness;

    kernels->advectDye.amount = 0.25f + 0.75f * settings.dyeAmount;
    kernels->advectDye.fade = std::exp(-stepSeconds / settings.fadeSeconds);
    kernels->advectDye.glowFade = std::exp(-stepSeconds / 0.45f);
    kernels->advectDye.softness = settings.softness;

    unusedSeconds += std::max(frame.delta, 0.f);

    for (auto count = 0; count < mostStepsPerFrame && unusedSeconds >= stepSeconds;
         ++count)
    {
        step(pass);
        unusedSeconds -= stepSeconds;
    }

    unusedSeconds = std::min(unusedSeconds, stepSeconds);
}

void Simulation::step(ComputePass& pass)
{
    simulatedSeconds += stepSeconds;
    kernels->force.time = simulatedSeconds;
    kernels->divergence.time = simulatedSeconds;
    kernels->emission.time = simulatedSeconds;

    auto moveInto = [&](Swapped& textures, auto& kernel, Size size)
    {
        dispatchInto(
            pass, kernel, fit(textures.getBack(), size, TextureFormat::RGBA16Float));
        textures.swap();
    };

    kernels->advectVelocity.velocity = getVelocity();
    moveInto(velocity, kernels->advectVelocity, grid);

    kernels->curl.velocity = getVelocity();
    dispatchInto(pass, kernels->curl, fit(curl, grid, TextureFormat::RGBA16Float));

    kernels->force.velocity = getVelocity();
    kernels->force.curl = *curl;
    moveInto(velocity, kernels->force, grid);

    kernels->divergence.velocity = getVelocity();
    dispatchInto(
        pass, kernels->divergence, fit(divergence, grid, TextureFormat::R32Float));

    solvePressure(pass);

    kernels->project.velocity = getVelocity();
    kernels->project.pressure = *pressure;
    moveInto(velocity, kernels->project, grid);

    auto emissionSize = Size {grid.width * 2, grid.height * 2};
    dispatchInto(pass,
                 kernels->emission,
                 fit(emission, emissionSize, TextureFormat::RGBA16Float));

    kernels->advectDye.velocity = getVelocity();
    kernels->advectDye.dye = getDye();
    kernels->advectDye.emission = *emission;
    moveInto(dye,
             kernels->advectDye,
             {grid.width * dyePerCell, grid.height * dyePerCell});
}

void Simulation::solvePressure(ComputePass& pass)
{
    auto& kernel = kernels->pressure;
    kernel.pressure = *pressure;
    kernel.divergence = *divergence;
    kernel.columns = grid.width;
    kernel.rows = grid.height;

    for (auto half = 0; half < pressureSweeps * 2; ++half)
    {
        kernel.parity = static_cast<unsigned>(half % 2);
        pass.dispatch(kernel, grid.width / 2, grid.height);
    }
}

} // namespace ShaderVST::Ink
