#include "VisualizerPlugin.h"

namespace MakeASound
{

ModuleDescription describeModule()
{
    auto module = ModuleDescription {};
    module.vendor = "Eyal Amir";
    module.manufacturerCode = "EyAm";
    module.plugins.add(
        {.name = "ShaderVST",
         .category = Category::Effect,
         .pluginCode = "ShVz",
         .create = [] { return EA::makeOwned<ShaderVST::VisualizerPlugin>(); }});
    return module;
}

} // namespace MakeASound
