#include <ShaderVST/Performance/Decimator.h>

#include <NanoTest/NanoTest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <vector>

using namespace nano;
using namespace ShaderVST;

namespace
{
constexpr auto newRate = 48000;

using Samples = std::vector<float>;
using Stereo = std::array<Samples, 2>;

Samples makeTone(double frequency, int sampleRate)
{
    auto tone = Samples(static_cast<std::size_t>(sampleRate / 2));

    for (auto n = std::size_t {0}; n < tone.size(); ++n)
        tone[n] =
            static_cast<float>(std::sin(2.0 * std::numbers::pi * frequency
                                        * static_cast<double>(n) / sampleRate));

    return tone;
}

// In blocks of these sizes, over and over.
Stereo decimate(int factor, const Stereo& input, const std::vector<int>& blockSizes)
{
    auto decimator = Decimator {factor, 2};
    auto total = static_cast<int>(input[0].size());
    auto result = Stereo {};
    auto start = 0;

    for (auto block = std::size_t {0}; start < total; ++block)
    {
        auto size = std::min(blockSizes[block % blockSizes.size()], total - start);
        auto output = Stereo {};

        for (auto& channel: output)
            channel.resize(static_cast<std::size_t>((size + factor - 1) / factor));

        auto from = std::array {input[0].data() + start, input[1].data() + start};
        auto to = std::array {output[0].data(), output[1].data()};
        auto numWritten = decimator.process(from.data(), size, to.data());
        check(numWritten <= static_cast<int>(output[0].size()));

        for (auto channel = std::size_t {0}; channel < 2; ++channel)
            result[channel].insert(result[channel].end(),
                                   output[channel].begin(),
                                   output[channel].begin() + numWritten);

        start += size;
    }

    return result;
}

// Relative to the tone that went in, once the filter has filled up.
double getGain(int factor, double frequency)
{
    auto tone = makeTone(frequency, factor * newRate);
    auto output = decimate(factor, {tone, tone}, {512})[0];
    auto sum = 0.0;
    auto count = 0;

    for (auto n = std::size_t {200}; n < output.size(); ++n, ++count)
        sum += static_cast<double>(output[n]) * output[n];

    return std::sqrt(2.0 * sum / count);
}
} // namespace

auto tPasses = test("Decimator/keepsWhatCanBeHeard") = []
{
    for (auto factor: {2, 4})
        for (auto frequency: {100.0, 1000.0, 10000.0, 20000.0})
            check(std::abs(getGain(factor, frequency) - 1.0) < 0.002);
};

auto tRemoves = test("Decimator/removesWhatWouldFoldBack") = []
{
    // 80 dB.
    for (auto frequency: {24500.0, 27000.0, 40000.0, 47000.0})
        check(getGain(2, frequency) < 1e-4);

    for (auto frequency: {24500.0, 47000.0, 49000.0, 72000.0, 95000.0})
        check(getGain(4, frequency) < 1e-4);
};

auto tBlocks = test("Decimator/givesTheSameForEverySplit") = []
{
    for (auto factor: {2, 4})
    {
        auto input = Stereo {makeTone(1000.0, factor * newRate),
                             makeTone(3000.0, factor * newRate)};
        auto whole = decimate(factor, input, {static_cast<int>(input[0].size())});

        check(whole[0].size() == input[0].size() / static_cast<std::size_t>(factor));
        check(whole[0] != whole[1]);

        for (auto& sizes: std::vector<std::vector<int>> {
                 {1}, {3}, {512}, {511}, {1, 7, 1024, 0, 2, 333}})
            check(decimate(factor, input, sizes) == whole);
    }
};
