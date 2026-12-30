#include "RecordedScenes.h"

#include <ShaderVST/Performance/PerformanceReader.h>
#include <ShaderVST/Scenes/Registry.h>

#include <algorithm>
#include <exception>
#include <iterator>

namespace ShaderVST
{
namespace
{
std::string listNames(const SceneInfos& scenes)
{
    auto text = std::string {};

    for (auto index = std::size_t {0}; index < scenes.size(); ++index)
    {
        if (index > 0)
            text += index + 1 == scenes.size() ? " and " : ", ";

        text += scenes[index]->name;
    }

    return text;
}
} // namespace

SceneInfos findRecordedScenes(const eacp::FilePath& recording)
{
    auto all = getScenes();
    auto found = SceneInfos {};

    try
    {
        auto ids = PerformanceReader {recording}.getTexts("scene");
        auto isShown = [&](const SceneInfo* scene)
        { return std::ranges::find(ids, scene->id) != ids.end(); };
        std::ranges::copy_if(all, std::back_inserter(found), isShown);
    }
    catch (const std::exception&)
    {
    }

    return found.empty() ? SceneInfos {all.begin(), all.end()} : found;
}

bool canAnyBeTransparent(const SceneInfos& scenes)
{
    return std::ranges::any_of(
        scenes, [](const SceneInfo* scene) { return scene->canBeTransparent(); });
}

std::vector<std::string> describeTransparency(const SceneInfos& scenes)
{
    auto solid = scenes;
    std::erase_if(solid,
                  [](const SceneInfo* scene) { return scene->canBeTransparent(); });

    if (solid.empty())
        return {"To put the visuals over another video.", "To put over a video."};

    auto isOne = solid.size() == 1;

    if (solid.size() == scenes.size())
        return {listNames(solid) + (isOne ? " has" : " have")
                    + " no background to leave out.",
                "There is no background to leave out."};

    return {listNames(solid) + (isOne ? " stays" : " stay") + " solid.",
            std::to_string(solid.size()) + " of the visuals "
                + (isOne ? "stays" : "stay") + " solid."};
}

} // namespace ShaderVST
