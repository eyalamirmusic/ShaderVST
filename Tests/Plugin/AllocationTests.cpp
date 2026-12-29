#include "../Common/TestFolder.h"

#include <Visualizer/VisualizerPlugin.h>

#include <NanoTest/NanoTest.h>
#include <ScopedMemoryAllocations/Allocations.h>

using namespace nano;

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

auto tNoAllocation = test("VisualizerPlugin/processesWithoutTheHeap") = []
{
    constexpr auto numChannels = 2;
    constexpr auto numSamples = 4096;

    auto plugin = ShaderVST::VisualizerPlugin {};
    auto audio = MakeASound::Buffer {numChannels, numSamples};
    auto context = MakeASound::ProcessContext {};
    context.prepare(plugin.getBusLayout());
    context.inputs[0].referTo(
        audio.getChannelPointers(), numChannels, numSamples, 0);
    context.outputs[0].referTo(
        audio.getChannelPointers(), numChannels, numSamples, 0);

    // Through an operator the compiler may not leave out, so this proves that the heap
    // is watched at all.
    auto isWatched =
        countHeapUse([] { ::operator delete(::operator new(1000)); }) > 0;
    check(isWatched);

    // Long enough to fill the tap too.
    auto play = [&]
    {
        for (auto block = 0; block < 40; ++block)
            plugin.process(context);
    };

    check(countHeapUse(play) == 0);

    auto folder = ShaderVST::TestFolder {};
    plugin.startPerformance(folder.folder.path());
    check(countHeapUse(play) == 0);
    check(countHeapUse([&] { plugin.reset(); }) == 0);
    check(countHeapUse(play) == 0);
    check(!plugin.performance.isInterrupted());
    plugin.performance.discard();
    check(countHeapUse(play) == 0);
};
