#pragma once

#include <ShaderVST/Render/Palette.h>
#include <ShaderVST/Render/Scene.h>

#include <string>
#include <vector>

namespace ShaderVST
{

struct BenchmarkOptions
{
    std::vector<const SceneInfo*> scenes;

    // scene.control=value, or control=value for a shared control of every scene.
    std::vector<std::string> settings;

    const Palette* palette = &getPalettes()[0];

    // In pixels.
    int width = 1280;
    int height = 720;

    float scale = 1.f;
    int frames = 120;
};

// Times every scene while it plays synthetic music, and prints a table.
void runBenchmark(const BenchmarkOptions& options);

} // namespace ShaderVST
