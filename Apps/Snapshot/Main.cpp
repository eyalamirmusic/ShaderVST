#include "Benchmark.h"
#include "HeadlessRenderer.h"
#include "RecordedMusic.h"

#include <ShaderVST/Scenes/Registry.h>
#include <Visualizer/MovieRender.h>

#include <eacp/Core/Threads/EventLoop.h>

#include <cstdio>
#include <cstdlib>
#include <exception>
#include <stdexcept>
#include <string>
#include <vector>

using namespace ShaderVST;

namespace
{
struct Arguments
{
    std::vector<std::string> positional;
    std::vector<std::string> settings;
    std::string palette;
    std::string wav;
    std::string size;
    double silence = 0.0;
    float scale = 1.f;
    int frames = BenchmarkOptions {}.frames;
    bool playsMusic = true;
    bool listsScenes = false;
    bool measures = false;
    bool rendersMovie = false;
    bool isTransparent = false;
};

double getNumber(const std::string& text)
{
    auto end = std::size_t {0};
    auto value = 0.0;

    try
    {
        value = std::stod(text, &end);
    }
    catch (const std::exception&)
    {
        end = 0;
    }

    if (end == 0 || end != text.size())
        throw std::runtime_error("Not a number: " + text);

    return value;
}

Arguments parse(const std::vector<std::string>& words)
{
    auto arguments = Arguments {};

    for (auto index = std::size_t {0}; index < words.size(); ++index)
    {
        auto& word = words[index];
        auto next = [&]() -> const std::string&
        {
            if (++index >= words.size())
                throw std::runtime_error(words[index - 1] + " needs a value");

            return words[index];
        };

        if (word == "--set")
            arguments.settings.push_back(next());
        else if (word == "--palette")
            arguments.palette = next();
        else if (word == "--wav")
            arguments.wav = next();
        else if (word == "--list")
            arguments.listsScenes = true;
        else if (word == "--benchmark")
            arguments.measures = true;
        else if (word == "--movie")
            arguments.rendersMovie = true;
        else if (word == "--transparent")
            arguments.isTransparent = true;
        else if (word == "--size")
            arguments.size = next();
        else if (word == "--frames")
            arguments.frames = static_cast<int>(getNumber(next()));
        else if (word == "--scale")
            arguments.scale = static_cast<float>(getNumber(next()));
        else if (word == "--then-silence")
            arguments.silence = getNumber(next());
        else if (word == "--silence")
            arguments.playsMusic = false;
        else if (word.starts_with("--"))
            throw std::runtime_error("Unknown option " + word);
        else
            arguments.positional.push_back(word);
    }

    return arguments;
}

void printControls(std::span<const Control> controls)
{
    for (auto& control: controls)
    {
        std::printf("    %-16s %s to %s, default %s\n",
                    std::string {control.id}.c_str(),
                    control.getText(control.min).c_str(),
                    control.getText(control.max).c_str(),
                    control.getText(control.defaultValue).c_str());
    }
}

void printList()
{
    for (auto* scene: getScenes())
    {
        std::printf("  %s%s\n",
                    std::string {scene->id}.c_str(),
                    scene->canBeTransparent() ? " (can be --transparent)" : "");
        printControls(scene->controls);
    }

    std::puts("  every scene");
    printControls(Look::getControls());
    printControls(Analysis::getControls());
    std::puts("  palettes");

    for (auto& palette: getPalettes())
        std::printf("    %s\n", std::string {palette.id}.c_str());
}

int printUsage()
{
    std::puts(
        "ShaderVSTSnapshot <scene-id> <file.png> [seconds = 4] [width = 1280]"
        " [height = 720]\n"
        "  [--set control=value]... [--palette id] [--wav file] [--silence]\n"
        "  [--then-silence seconds] [--scale pixels-per-point]\n"
        "  [--transparent, which leaves out the background if the scene can]\n"
        "ShaderVSTSnapshot --benchmark [scene-id...] [--size WxH] [--frames N]\n"
        "  [--set scene.control=value]... [--palette id]\n"
        "ShaderVSTSnapshot --movie <performance.shadervst> <file.mp4>\n"
        "  [width = 1920] [height = 1080] [frames-per-second = 60]\n"
        "  [--transparent, for a .mov file without the background]\n"
        "ShaderVSTSnapshot --list\n");
    printList();
    return EXIT_FAILURE;
}

const SceneInfo& getScene(const std::string& id)
{
    if (auto* scene = findScene(id))
        return *scene;

    throw std::runtime_error("Unknown scene " + id);
}

const Palette& getChosenPalette(const Arguments& arguments)
{
    if (arguments.palette.empty())
        return getPalettes()[0];

    if (auto* palette = findPalette(arguments.palette))
        return *palette;

    throw std::runtime_error("Unknown palette " + arguments.palette);
}

void checkGPU()
{
    if (!eacp::GPU::Device::shared().isValid())
        throw std::runtime_error("No valid GPU");
}

int measureScenes(const Arguments& arguments)
{
    checkGPU();

    auto options = BenchmarkOptions {.scenes = {},
                                     .settings = arguments.settings,
                                     .palette = &getChosenPalette(arguments),
                                     .scale = arguments.scale,
                                     .frames = arguments.frames};

    for (const auto& id: arguments.positional)
        options.scenes.push_back(&getScene(id));

    if (options.scenes.empty())
        options.scenes.assign(getScenes().begin(), getScenes().end());

    if (!arguments.size.empty())
    {
        auto cross = arguments.size.find('x');

        if (cross == std::string::npos)
            throw std::runtime_error("Expected --size WxH: " + arguments.size);

        options.width = static_cast<int>(getNumber(arguments.size.substr(0, cross)));
        options.height =
            static_cast<int>(getNumber(arguments.size.substr(cross + 1)));
    }

    if (options.width < 1 || options.height < 1 || options.scale <= 0.f
        || options.frames < 1)
        throw std::runtime_error("The size, scale and frames must be above 0");

    runBenchmark(options);
    return EXIT_SUCCESS;
}

int writeSnapshot(const Arguments& arguments)
{
    auto& words = arguments.positional;

    if (words.size() < 2)
        return printUsage();

    auto& scene = getScene(words[0]);
    checkGPU();

    auto getPositional = [&](std::size_t index, double fallback)
    { return words.size() > index ? getNumber(words[index]) : fallback; };

    auto width = static_cast<int>(getPositional(3, 1280));
    auto height = static_cast<int>(getPositional(4, 720));

    if (width < 1 || height < 1 || arguments.scale <= 0.f)
        throw std::runtime_error("The size and the scale must be above 0");

    auto renderer = HeadlessRenderer {scene, width, height, arguments.scale};
    renderer.palette = &getChosenPalette(arguments);
    renderer.transparentBackground = arguments.isTransparent;

    if (arguments.isTransparent && !scene.canBeTransparent())
        std::printf("%s has no background to leave out: it stays opaque\n",
                    words[0].c_str());

    for (auto& setting: arguments.settings)
        renderer.applySetting(setting);

    if (!arguments.wav.empty())
        renderer.setMusic(EA::makeOwned<RecordedMusic>(arguments.wav));

    auto seconds = getPositional(2, 4);
    auto image = arguments.playsMusic ? renderer.playMusic(seconds)
                                      : renderer.playSilence(seconds);

    if (arguments.silence > 0.0)
        image = renderer.playSilence(arguments.silence);

    auto loudness = renderer.getRenderer()->getLoudness().getLoudness();
    std::printf("loudness: low %.2f, mid %.2f, high %.2f, all %.2f\n",
                static_cast<double>(loudness.low),
                static_cast<double>(loudness.mid),
                static_cast<double>(loudness.high),
                static_cast<double>(loudness.all));

    image.save(words[1]);
    return EXIT_SUCCESS;
}

int renderMovie(const Arguments& arguments)
{
    auto& words = arguments.positional;

    if (words.size() < 2)
        return printUsage();

    auto options = MovieOptions {.performance = words[0], .movie = words[1]};

    // Nothing else needs this thread.
    options.slice = eacp::Time::MS {100};

    auto setNumber = [&](std::size_t index, int& number)
    {
        if (words.size() > index)
            number = static_cast<int>(getNumber(words[index]));
    };

    setNumber(2, options.format.width);
    setNumber(3, options.format.height);
    setNumber(4, options.format.framesPerSecond);
    options.format.transparentBackground = arguments.isTransparent;

    auto stopwatch = eacp::Time::Stopwatch {};
    auto problem = std::string {};
    auto render =
        MovieRender {options, [&](const std::string& error) { problem = error; }};
    auto isOver = [&] { return !render.isRunning(); };

    while (!eacp::Threads::runEventLoopUntil(isOver, eacp::Time::MS {1000}))
    {
        std::printf("%.0f%%\n", render.getProgress() * 100.0);
        std::fflush(stdout);
    }

    if (!problem.empty())
        throw std::runtime_error(problem);

    std::printf("%.1f s\n", stopwatch.elapsedMilliseconds() / 1000.0);
    return EXIT_SUCCESS;
}

int run(const Arguments& arguments)
{
    if (arguments.listsScenes)
    {
        printList();
        return EXIT_SUCCESS;
    }

    if (arguments.rendersMovie)
        return renderMovie(arguments);

    return arguments.measures ? measureScenes(arguments) : writeSnapshot(arguments);
}
} // namespace

int main(int argc, char** argv)
{
    try
    {
        return run(parse({argv + 1, argv + argc}));
    }
    catch (const std::exception& error)
    {
        std::fprintf(stderr, "%s\n", error.what());
        return EXIT_FAILURE;
    }
}
