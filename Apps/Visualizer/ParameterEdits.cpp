#include "ParameterEdits.h"

namespace ShaderVST
{

ParameterEdits::ParameterEdits(MakeASound::Plugin& pluginToUse)
    : plugin(pluginToUse)
{
}

void ParameterEdits::begin(const MakeASound::Parameter& param)
{
    if (auto* host = plugin.hostEditListener())
        host->beginParameterEdit(param.index());
}

void ParameterEdits::end(const MakeASound::Parameter& param)
{
    if (auto* host = plugin.hostEditListener())
        host->endParameterEdit(param.index());
}

void ParameterEdits::change(MakeASound::Parameter& param, float newValue)
{
    param.setValue(newValue);

    if (auto* host = plugin.hostEditListener())
        host->performParameterEdit(param.index(), param.getNormalized());
}

void ParameterEdits::set(MakeASound::Parameter& param, float newValue)
{
    begin(param);
    change(param, newValue);
    end(param);
}

void ParameterEdits::beginGroup()
{
    if (auto* host = plugin.hostEditListener())
        host->beginParameterEditGroup();
}

void ParameterEdits::endGroup()
{
    if (auto* host = plugin.hostEditListener())
        host->endParameterEditGroup();
}

} // namespace ShaderVST
