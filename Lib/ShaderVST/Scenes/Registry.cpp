#include "Registry.h"

namespace ShaderVST
{

#define SHADERVST_SCENE(name) const SceneInfo& get##name##Scene();
#include "SceneList.inc"
#undef SHADERVST_SCENE

std::span<const SceneInfo* const> getScenes()
{
#define SHADERVST_SCENE(name) &get##name##Scene(),
    static const SceneInfo* const scenes[] = {
#include "SceneList.inc"
    };
#undef SHADERVST_SCENE

    return scenes;
}

const SceneInfo* findScene(std::string_view id)
{
    for (auto* scene: getScenes())
        if (scene->id == id)
            return scene;

    return nullptr;
}

} // namespace ShaderVST
