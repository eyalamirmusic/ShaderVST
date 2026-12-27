#pragma once

#include <MakeASound/Plugin/MakeASoundPlugin.h>

namespace ShaderVST
{

// What the user changes in an editor, told to the host as gestures it can record and
// undo. Every begin() needs its end(). Message thread.
class ParameterEdits
{
public:
    explicit ParameterEdits(MakeASound::Plugin& pluginToUse);

    void begin(const MakeASound::Parameter& param);
    void end(const MakeASound::Parameter& param);

    // Between begin() and end().
    void change(MakeASound::Parameter& param, float newValue);

    // A whole gesture.
    void set(MakeASound::Parameter& param, float newValue);

    // Several gestures, which a host may take as one.
    void beginGroup();
    void endGroup();

private:
    MakeASound::Plugin& plugin;
};

} // namespace ShaderVST
