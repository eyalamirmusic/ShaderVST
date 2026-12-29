#include "PerformanceHelpers.h"

#include <eacp/Core/Utils/Time.h>

#include <NanoTest/NanoTest.h>
#include <ScopedMemoryAllocations/Allocations.h>

using namespace nano;
using namespace ShaderVST;

namespace
{
template <typename Function>
int countHeapUse(Function&& function)
{
    auto count = 0;
    EA::Allocations::setViolationHandler([&count] { ++count; });

    {
        auto ban = EA::Allocations::ScopedSetter {};
        function();
    }

    EA::Allocations::setViolationHandler({});
    return count;
}
} // namespace

auto tNoAllocation = test("PerformanceRecorder/takesAudioWithoutTheHeap") = []
{
    constexpr auto numFrames = 4096;

    auto folder = TestFolder {};
    auto controls = TestControls {};
    auto audio = makeNoise(2, numFrames);
    auto channels = getPointers(audio);
    auto recorder = PerformanceRecorder {};
    auto options = PerformanceOptions {.folder = folder.folder.path()};

    // Long enough to fill what the recorder holds.
    auto push = [&]
    {
        for (auto block = 0; block < 400; ++block)
            recorder.pushAudio(channels.data(), {}, numFrames);
    };

    // Through an operator the compiler may not leave out, so this proves that the heap
    // is watched at all.
    check(countHeapUse([] { ::operator delete(::operator new(1000)); }) > 0);
    check(countHeapUse(push) == 0);

    recorder.start(options, controls);
    check(countHeapUse(push) == 0);
    check(recorder.getDroppedFrames() > 0);

    eacp::Time::sleep(eacp::Time::MS {300});
    check(countHeapUse(push) == 0);

    check(
        countHeapUse([&] { recorder.pushAudio(channels.data(), {44100.0, 2}, 100); })
        == 0);
    check(recorder.isInterrupted());
    recorder.discard();
    check(countHeapUse(push) == 0);
};
