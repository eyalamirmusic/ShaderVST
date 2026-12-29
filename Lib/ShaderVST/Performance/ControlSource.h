#pragma once

#include <string>

namespace ShaderVST
{

// A host parameter as a performance keeps it.
struct RecordedControl
{
    bool operator==(const RecordedControl&) const = default;

    // The parameter's id in a session, such as "look.bloom".
    std::string id;
    float value = 0.f;

    // For a choice, the name that sessions save it by, which goes before the value: the
    // order of the choices may have changed since. Empty for a number.
    std::string text;
};

// Whatever shapes the picture, by index. All of it may be called from another thread
// while the values change, and must not wait.
class ControlSource
{
public:
    virtual ~ControlSource() = default;

    virtual int getNumControls() const = 0;
    virtual std::string getId(int index) const = 0;
    virtual float getValue(int index) const noexcept = 0;

    // What RecordedControl::text is for this value.
    virtual std::string getText(int index, float value) const = 0;
};

} // namespace ShaderVST
