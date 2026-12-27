#include <ShaderVST/Controls/ControlValues.h>

#include <NanoTest/NanoTest.h>

#include <cmath>
#include <limits>

using namespace nano;
using namespace ShaderVST;

namespace
{
enum class Shape
{
    Circle,
    Square,
    Star
};

constexpr std::string_view shapes[] = {"Circle", "Square", "Star"};

constexpr auto speed =
    Control::slider("speed", "Speed", 0.5f, 4.f, 1.f).withSkew(2.f).withUnit(" x");
constexpr auto count = Control::integer("count", "Count", 1, 9, 4);
constexpr auto amount = Control::percent("amount", "Amount", 0.5f);
constexpr auto mirror = Control::toggle("mirror", "Mirror", true);
constexpr auto shape = Control::choice("shape", "Shape", shapes, 1);
constexpr Control controls[] = {speed, count, amount, mirror, shape};

bool isNear(float a, float b)
{
    return std::abs(a - b) < 0.0001f;
}
} // namespace

auto tDefaults = test("Controls/startAtTheirDefaults") = []
{
    auto state = ControlState {controls};
    auto values = ControlValues {controls, state.getValues()};

    check(state.getValues().size() == std::size(controls));
    check(values.getFloat(speed) == 1.f);
    check(values.getInt(count) == 4);
    check(values.getFloat(amount) == 0.5f);
    check(values.getBool(mirror));
    check(values.getSwitch(mirror) == 1.f);
    check(values.getChoice<Shape>(shape) == Shape::Square);
};

auto tLookup = test("Controls/areFoundById") = []
{
    check(findControl(controls, "speed") == 0);
    check(findControl(controls, "shape") == 4);
    check(findControl(controls, "Speed") == -1);
    check(findControl({}, "speed") == -1);
};

auto tMissing = test("Controls/readDefaultsWhereValuesAreMissing") = []
{
    const float values[] = {3.f};
    auto read = ControlValues {controls, values};

    check(read.getFloat(speed) == 3.f);
    check(read.getInt(count) == 4);
    check(read.getBool(mirror));
};

auto tClamping = test("Controls/clampEveryRead") = []
{
    const float values[] = {
        100.f, 3.6f, std::numeric_limits<float>::quiet_NaN(), 0.2f, 7.f};
    auto read = ControlValues {controls, values};

    check(read.getFloat(speed) == 4.f);
    check(read.getInt(count) == 4);
    check(read.getFloat(amount) == 0.5f);
    check(!read.getBool(mirror));
    check(read.getChoice<Shape>(shape) == Shape::Star);
};

auto tState = test("Controls/setClampsAndRejectsUnknownIds") = []
{
    auto state = ControlState {controls};

    check(state.set("count", 40.f));
    check(state.getValues()[1] == 9.f);
    check(!state.set("missing", 1.f));

    state.reset();
    check(state.getValues()[1] == 4.f);
};

auto tNormalized = test("Controls/convertToTheKnobsTravelAndBack") = []
{
    check(speed.fromNormalized(0.f) == 0.5f);
    check(speed.fromNormalized(1.f) == 4.f);
    check(speed.fromNormalized(0.5f) < 2.f);

    for (auto value: {0.5f, 0.9f, 2.f, 4.f})
        check(isNear(speed.fromNormalized(speed.toNormalized(value)), value));

    check(shape.fromNormalized(shape.toNormalized(2.f)) == 2.f);
};

auto tText = test("Controls/readBackTheTextTheyWrite") = []
{
    check(speed.getText(1.5f) == "1.50 x");
    check(count.getText(4.f) == "4");
    check(amount.getText(0.25f) == "25%");
    check(mirror.getText(0.f) == "Off");
    check(shape.getText(2.f) == "Star");

    for (auto& control: controls)
        for (auto value: {control.min, control.defaultValue, control.max})
        {
            auto parsed = control.parse(control.getText(value));
            check(parsed && isNear(*parsed, value));
        }
};

auto tParse = test("Controls/rejectTextTheyCannotRead") = []
{
    check(speed.parse("2") == 2.f);
    check(speed.parse("99") == 4.f);
    check(amount.parse("0.25") == 0.25f);
    check(!speed.parse("fast"));
    check(!speed.parse("2 Hz"));
    check(!shape.parse("Triangle"));

    auto state = ControlState {controls};
    check(state.setText("shape", "Star"));
    check(!state.setText("shape", "Triangle"));
    check(state.getValues()[4] == 2.f);
};
