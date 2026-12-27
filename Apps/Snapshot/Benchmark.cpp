#include "Benchmark.h"
#include "HeadlessRenderer.h"

#include <ShaderVST/Scenes/Registry.h>

#include <eacp/Core/Utils/Time.h>
#include <eacp/GPU/Device/Device.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <stdexcept>

namespace ShaderVST
{
namespace
{
constexpr auto oneFrame = 1.0 / 60.0;
constexpr auto numFirstFrames = 10;
constexpr auto numWarmUpFrames = 60;

struct SceneTimes
{
    eacp::Time::Samples gpu;
    eacp::Time::Samples wall;

    double longestFirst = 0.0;
    int longestFirstNumber = 0;
};

// The GPU reports a frame while a later one is drawn.
class GPUFrameTimes
{
public:
    void takeNewest(eacp::Time::Samples& samples)
    {
        const auto& timings = eacp::GPU::Device::shared().lastFrameTimings();

        if (timings.frameIndex <= newest)
            return;

        newest = timings.frameIndex;
        samples.add(timings.milliseconds);
    }

private:
    std::uint64_t newest = eacp::GPU::Device::shared().frameIndex();
};

const SceneInfo& getSceneOf(const std::string& setting,
                            const BenchmarkOptions& options)
{
    auto id = setting.substr(0, setting.find('.'));

    for (auto* scene: options.scenes)
        if (scene->id == id)
            return *scene;

    throw std::runtime_error("Not a scene of this benchmark: " + setting);
}

bool isForOneScene(const std::string& setting)
{
    return setting.find('.') < setting.find('=');
}

void applySettings(HeadlessRenderer& renderer,
                   const SceneInfo& scene,
                   const BenchmarkOptions& options)
{
    for (const auto& setting: options.settings)
    {
        if (!isForOneScene(setting))
            renderer.applySetting(setting);
        else if (&getSceneOf(setting, options) == &scene)
            renderer.applySetting(setting.substr(setting.find('.') + 1));
    }
}

template <typename Draw>
double getMilliseconds(Draw&& draw)
{
    auto taken = eacp::Time::Stopwatch {};
    draw();
    return taken.elapsedMilliseconds();
}

// The first frame creates the scene, and the second is the first with its model.
// Loading the model in between is not timed: it holds up no frame.
void measureFirstFrames(HeadlessRenderer& renderer, SceneTimes& times)
{
    for (auto number = 1; number <= numFirstFrames; ++number)
    {
        auto taken = getMilliseconds(
            [&]
            {
                if (number == 1)
                    renderer.drawAgain();
                else
                    renderer.playMusic(oneFrame);
            });

        if (taken > times.longestFirst)
        {
            times.longestFirst = taken;
            times.longestFirstNumber = number;
        }

        renderer.waitUntilReady();
    }
}

SceneTimes measure(const SceneInfo& scene, const BenchmarkOptions& options)
{
    auto times = SceneTimes {};
    auto renderer =
        HeadlessRenderer {scene, options.width, options.height, options.scale};
    renderer.palette = options.palette;
    applySettings(renderer, scene, options);

    measureFirstFrames(renderer, times);
    renderer.playMusic(numWarmUpFrames * oneFrame);

    auto gpuTimes = GPUFrameTimes {};

    for (auto frame = 0; frame < options.frames; ++frame)
    {
        times.wall.add(getMilliseconds([&] { renderer.playMusic(oneFrame); }));
        gpuTimes.takeNewest(times.gpu);
    }

    renderer.drawAgain();
    gpuTimes.takeNewest(times.gpu);
    return times;
}

void printHeader(const BenchmarkOptions& options, bool hasGPUTimes)
{
    std::printf(
        "%d frames at %dx%d, in milliseconds. %s\n"
        "Wall: a frame until its picture is read back. First 10: the longest "
        "wall time\nfrom a scene's creation, and which frame it was.\n\n",
        options.frames,
        options.width,
        options.height,
        hasGPUTimes ? "GPU: the whole frame."
                    : "NO GPU TIMES on this device: wall-clock times only.");
    std::printf("%-14s %10s %10s %12s %16s\n",
                "scene",
                "GPU median",
                "GPU 95%",
                "wall median",
                "first 10");
}

void printTimes(const SceneInfo& scene, const SceneTimes& times)
{
    std::printf("%-14s ", std::string {scene.id}.c_str());

    if (times.gpu.isEmpty())
        std::printf("%10s %10s ", "-", "-");
    else
        std::printf(
            "%10.2f %10.2f ", times.gpu.median(), times.gpu.percentile(0.95));

    std::printf("%12.2f %10.1f (#%d)\n",
                times.wall.median(),
                times.longestFirst,
                times.longestFirstNumber);
    std::fflush(stdout);
}
} // namespace

void runBenchmark(const BenchmarkOptions& options)
{
    for (const auto& setting: options.settings)
        if (isForOneScene(setting))
            getSceneOf(setting, options);

    // Known only once a frame has begun. It also starts the driver, whose time is no
    // scene's fault.
    HeadlessRenderer {*getScenes()[0], 16, 16}.drawAgain();
    printHeader(options, eacp::GPU::Device::shared().supportsPassTimings());

    for (auto* scene: options.scenes)
        printTimes(*scene, measure(*scene, options));
}

} // namespace ShaderVST
