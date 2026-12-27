#include "GPUSpectrumAnalyzer.h"

#include "GPUSpectrumKernels.h"

#include <MakeASound/GPU/GPUFFT.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <numbers>
#include <span>
#include <vector>

namespace ShaderVST
{
using MakeASound::ConstChannel;
using MakeASound::GPUFFT;

namespace
{
constexpr auto maxSpectrumCount = 4096;
constexpr auto lowestDecibels = -200.0;
constexpr auto midFrequency = 250.0;
constexpr auto trebleFrequency = 4000.0;
constexpr auto crossfadeOctaves = 1.0;
constexpr auto lowestOnsetFrequency = 30.0;
constexpr auto highestOnsetFrequency = 150.0;
constexpr auto fluxPastSeconds = 0.06;
constexpr auto typicalRiseSeconds = 1.5;
constexpr auto pulseSeconds = 0.15;
constexpr auto numUploads = eacp::GPU::StreamingBuffers::framesInFlight + 1;
constexpr auto largestSample = 1.0e6f;
constexpr auto smallestSample = 1.0e-15f;

std::int64_t getFloatBytes(int numFloats) noexcept
{
    return static_cast<std::int64_t>(numFloats)
           * static_cast<std::int64_t>(sizeof(float));
}

eacp::GPU::Buffer makeStorage(eacp::GPU::Device& device,
                              const std::vector<float>& values)
{
    return device.makeBuffer(std::span<const float> {values},
                             eacp::GPU::BufferUsage::Storage);
}

eacp::GPU::Buffer makeSilentStorage(eacp::GPU::Device& device, int numFloats)
{
    return makeStorage(device,
                       std::vector<float>(static_cast<std::size_t>(numFloats)));
}

eacp::GPU::Buffer makeOnsetStorage(eacp::GPU::Device& device)
{
    auto values = std::vector<float>(Detail::GPUSpectrumOnsetKernel::numValues);
    values[GPUSpectrumAnalyzer::onsetAgeSeconds] =
        static_cast<float>(GPUSpectrumAnalyzer::maxOnsetAgeSeconds);
    return makeStorage(device, values);
}

template <typename Kernel>
void dispatchInOrder(eacp::GPU::ComputePass& pass, Kernel& kernel, int numThreads)
{
    pass.dispatch(kernel, numThreads);
    pass.barrier();
}

template <typename... Resources>
bool areValid(const Resources&... resources)
{
    return (resources.isValid() && ...);
}

bool isCount(int count) noexcept
{
    return count >= 1 && count <= maxSpectrumCount;
}

bool isRange(double low, double high) noexcept
{
    return std::isfinite(low) && std::isfinite(high) && low < high;
}

bool isDecibelRange(double low, double high) noexcept
{
    return low >= lowestDecibels && isRange(low, high);
}

bool isNonNegative(double value) noexcept
{
    return std::isfinite(value) && value >= 0.0;
}

void setIfNonNegative(double& option, double value) noexcept
{
    if (isNonNegative(value))
        option = value;
}

float getSafeSample(float sample) noexcept
{
    auto isUsable = std::isfinite(sample) && std::abs(sample) >= smallestSample;
    return isUsable ? std::clamp(sample, -largestSample, largestSample) : 0.f;
}

float getKeptProportion(double deltaSeconds, double timeConstant) noexcept
{
    return timeConstant > 0.0
               ? static_cast<float>(std::exp(-deltaSeconds / timeConstant))
               : 0.f;
}

double getOctaves(double from, double to) noexcept
{
    return std::log2(to / from);
}

// The last samples of one channel, the oldest at the index that comes next.
class SampleRing
{
public:
    explicit SampleRing(int size)
        : samples(static_cast<std::size_t>(size))
    {
    }

    void clear() noexcept
    {
        std::ranges::fill(samples, 0.f);
        oldest = 0;
    }

    void add(float sample) noexcept
    {
        samples[oldest] = getSafeSample(sample);
        oldest = (oldest + 1) % samples.size();
    }

    std::span<const float> getOlder() const noexcept
    {
        return std::span {samples}.subspan(oldest);
    }

    std::span<const float> getNewer() const noexcept
    {
        return std::span {samples}.first(oldest);
    }

private:
    std::vector<float> samples;
    std::size_t oldest = 0;
};

struct SampleUpload
{
    SampleUpload(eacp::GPU::Device& device, int numSamples)
        : samples(device.makeBuffer(getFloatBytes(numSamples)))
    {
    }

    void write(const SampleRing& ring, int offset, bool isFree)
    {
        auto older = ring.getOlder();
        write(older, offset, isFree);
        write(ring.getNewer(), offset + static_cast<int>(older.size()), isFree);
    }

    void write(std::span<const float> source, int offset, bool isFree)
    {
        if (source.empty())
            return;

        auto bytes = getFloatBytes(static_cast<int>(source.size()));
        auto byteOffset = getFloatBytes(offset);

        if (isFree)
            samples.updateUnordered(source.data(), bytes, byteOffset);
        else
            samples.update(source.data(), bytes, byteOffset);
    }

    eacp::GPU::Buffer samples;
    std::uint64_t firstFreeFrame = 0;
};

// The magnitudes of both channels' last samples, at one FFT size.
struct StereoTransform
{
    StereoTransform(int sizeToUse, eacp::GPU::Device& device)
        : size(sizeToUse)
        , left(size, device)
        , right(size, device)
        , windowedLeft(device.makeBuffer(getFloatBytes(size)))
        , windowedRight(device.makeBuffer(getFloatBytes(size)))
    {
    }

    bool prepare(eacp::GPU::Device& device)
    {
        kernel.windowedLeft = windowedLeft;
        kernel.windowedRight = windowedRight;
        kernel.radiansPerSample = static_cast<float>(2.0 * std::numbers::pi / size);
        kernel.scale = 2.f / static_cast<float>(size);
        kernel.prepare(device);

        return areValid(left, right, windowedLeft, windowedRight, kernel);
    }

    void encode(eacp::GPU::ComputePass& pass,
                const eacp::GPU::Buffer& samples,
                int endOfLeft,
                int endOfRight)
    {
        isStereo = endOfLeft != endOfRight;
        kernel.samples = samples;
        kernel.firstLeft = static_cast<unsigned>(endOfLeft - size);
        kernel.firstRight = static_cast<unsigned>(endOfRight - size);
        dispatchInOrder(pass, kernel, size);

        left.encode(pass, windowedLeft);

        if (isStereo)
            right.encode(pass, windowedRight);
    }

    const eacp::GPU::Buffer& getLeft() const noexcept
    {
        return left.getMagnitudes();
    }

    const eacp::GPU::Buffer& getRight() const noexcept
    {
        return isStereo ? right.getMagnitudes() : left.getMagnitudes();
    }

    int size = 0;
    bool isStereo = false;
    GPUFFT left;
    GPUFFT right;
    eacp::GPU::Buffer windowedLeft;
    eacp::GPU::Buffer windowedRight;
    Detail::GPUSpectrumWindowKernel kernel;
};

class HistoryClock
{
public:
    // Returns how many rows start.
    int advance(double deltaSeconds, double rowSeconds, int numRows) noexcept
    {
        auto numStarted = 1;

        if (rowSeconds > 0.0)
        {
            auto elapsed = secondsIntoRow + deltaSeconds;
            auto rowsElapsed = std::floor(elapsed / rowSeconds);

            secondsIntoRow = std::max(0.0, elapsed - rowsElapsed * rowSeconds);
            numStarted = static_cast<int>(
                std::min(rowsElapsed, static_cast<double>(numRows)));
        }

        newestRow = (newestRow + numStarted) % numRows;
        return numStarted;
    }

    int getNewestRow() const noexcept { return newestRow; }

    double getProgress(double rowSeconds) const noexcept
    {
        return rowSeconds > 0.0 ? std::min(1.0, secondsIntoRow / rowSeconds) : 0.0;
    }

private:
    int newestRow = 0;
    double secondsIntoRow = 0.0;
};
} // namespace

struct GPUSpectrumAnalyzer::Native
{
    Native(const GPUSpectrumOptions& optionsToUse, eacp::GPU::Device& deviceToUse)
        : options(optionsToUse)
        , device(deviceToUse)
        , size(options.isValid() ? options.fftSize : 0)
        , ringSize(size > 0 ? std::max(size, options.bassFftSize) : 0)
        , numBands(size > 0 ? options.numBands : 0)
        , numRows(size > 0 ? options.numHistoryRows : 0)
        , left(ringSize)
        , right(ringSize)
        , shortTransform(size, device)
        , longTransform(ringSize > size ? ringSize : 0, device)
        , waveform(makeSilentStorage(device, size))
        , stereoWaveform(makeSilentStorage(device, size * 2))
        , targets(makeSilentStorage(device, numBands * 3))
        , levels(makeSilentStorage(device, numBands))
        , stereoLevels(makeSilentStorage(device, numBands * 2))
        , peaks(makeSilentStorage(device, numBands))
        , peakAges(makeSilentStorage(device, numBands))
        , history(makeSilentStorage(device, numBands * numRows))
        , energies(makeSilentStorage(device, numEnergies))
        , past(makeSilentStorage(device, numFluxBands))
        , fluxes(makeSilentStorage(device, numFluxBands * 2))
        , onsets(makeOnsetStorage(device))
    {
        if (size > 0)
            valid = prepare();
    }

    bool prepare()
    {
        auto areTransformsReady =
            shortTransform.prepare(device)
            && (!hasLongTransform() || longTransform.prepare(device));

        prepareWaveform();
        prepareTargets();
        prepareLevels();
        prepareHistory();
        prepareEnergies();
        prepareOnsets();

        return areTransformsReady && areUploadsValid()
               && areValid(waveform,
                           stereoWaveform,
                           targets,
                           levels,
                           stereoLevels,
                           peaks,
                           peakAges,
                           history,
                           energies,
                           past,
                           fluxes,
                           onsets)
               && areValid(waveformKernel,
                           targetsKernel,
                           levelsKernel,
                           historyKernel,
                           energiesKernel,
                           fluxKernel,
                           onsetKernel);
    }

    bool areUploadsValid() const
    {
        return std::ranges::all_of(uploads,
                                   [](const SampleUpload& upload)
                                   { return upload.samples.isValid(); });
    }

    void prepareWaveform()
    {
        waveformKernel.waveform = waveform;
        waveformKernel.stereoWaveform = stereoWaveform;
        waveformKernel.prepare(device);
    }

    void prepareTargets()
    {
        auto crossover = hasLongTransform() ? options.bassCrossoverFrequency
                                            : options.minFrequency / 4.0;

        targetsKernel.targets = targets;
        targetsKernel.numBands = static_cast<unsigned>(numBands);
        targetsKernel.longBinsPerShortBin =
            static_cast<float>(getLongTransform().size) / static_cast<float>(size);
        targetsKernel.shortLastBin = static_cast<float>(size / 2);
        targetsKernel.longLastBin = static_cast<float>(getLongTransform().size / 2);
        targetsKernel.firstOctave =
            static_cast<float>(getOctaves(tiltPivotFrequency, options.minFrequency));
        targetsKernel.octavesPerBand = static_cast<float>(getOctavesPerBand());
        targetsKernel.crossoverOctave =
            static_cast<float>(getOctaves(tiltPivotFrequency, crossover));
        targetsKernel.crossfadeOctaves = static_cast<float>(crossfadeOctaves);
        targetsKernel.prepare(device);
    }

    void prepareLevels()
    {
        levelsKernel.targets = targets;
        levelsKernel.levels = levels;
        levelsKernel.stereoLevels = stereoLevels;
        levelsKernel.peaks = peaks;
        levelsKernel.peakAges = peakAges;
        levelsKernel.numBands = static_cast<unsigned>(numBands);
        levelsKernel.prepare(device);
    }

    void prepareHistory()
    {
        historyKernel.levels = levels;
        historyKernel.history = history;
        historyKernel.numBands = static_cast<unsigned>(numBands);
        historyKernel.numRows = static_cast<unsigned>(numRows);
        historyKernel.prepare(device);
    }

    void prepareEnergies()
    {
        energiesKernel.levels = levels;
        energiesKernel.energies = energies;
        energiesKernel.numBands = static_cast<unsigned>(numBands);
        energiesKernel.midStart = getFirstBandFrom(midFrequency);
        energiesKernel.trebleStart = getFirstBandFrom(trebleFrequency);
        energiesKernel.prepare(device);
    }

    void prepareOnsets()
    {
        auto logRange = std::log(highestOnsetFrequency / lowestOnsetFrequency);

        fluxKernel.past = past;
        fluxKernel.fluxes = fluxes;
        fluxKernel.logEdgeRatio = static_cast<float>(logRange / numFluxBands);
        fluxKernel.lastBin = static_cast<float>(size / 2);
        fluxKernel.prepare(device);

        onsetKernel.fluxes = fluxes;
        onsetKernel.onsets = onsets;
        onsetKernel.maxAge = static_cast<float>(maxOnsetAgeSeconds);
        onsetKernel.prepare(device);
    }

    bool hasLongTransform() const noexcept { return longTransform.size > 0; }

    const StereoTransform& getLongTransform() const noexcept
    {
        return hasLongTransform() ? longTransform : shortTransform;
    }

    double getOctavesPerBand() const noexcept
    {
        return getOctaves(options.minFrequency, options.maxFrequency)
               / options.numBands;
    }

    double getBandFrequency(int band) const noexcept
    {
        return options.minFrequency * std::exp2((band + 0.5) * getOctavesPerBand());
    }

    unsigned getFirstBandFrom(double frequency) const noexcept
    {
        auto band = 0;

        while (band < numBands && getBandFrequency(band) < frequency)
            ++band;

        return static_cast<unsigned>(band);
    }

    void setSampleRate(double sampleRateToUse) noexcept
    {
        if (sampleRate == sampleRateToUse)
            return;

        sampleRate = sampleRateToUse;
        left.clear();
        right.clear();
        numStereoSamplesLeft = 0;
        hasNewSamples = true;
    }

    void addMono(ConstChannel source) noexcept
    {
        addToRings(source, source);
        numStereoSamplesLeft = std::max(0, numStereoSamplesLeft - source.size());
    }

    void addStereo(ConstChannel leftSource, ConstChannel rightSource) noexcept
    {
        addToRings(leftSource, rightSource);

        if (!leftSource.empty() && !rightSource.empty())
            numStereoSamplesLeft = ringSize;
    }

    void addToRings(ConstChannel leftSource, ConstChannel rightSource) noexcept
    {
        auto numSamples = std::min(leftSource.size(), rightSource.size());

        for (auto i = std::max(0, numSamples - ringSize); i < numSamples; ++i)
        {
            left.add(leftSource[i]);
            right.add(rightSource[i]);
            hasNewSamples = true;
        }
    }

    void encode(eacp::GPU::ComputePass& pass, double deltaSeconds)
    {
        if (hasNewSamples)
            encodeTransforms(pass);

        encodeLevels(pass, deltaSeconds);
        encodeHistory(pass, deltaSeconds);
        dispatchInOrder(pass, energiesKernel, numEnergies);
        encodeOnsets(pass, deltaSeconds);
    }

    void encodeTransforms(eacp::GPU::ComputePass& pass)
    {
        auto isStereo = numStereoSamplesLeft > 0;
        auto& samples = uploadSamples(isStereo);
        auto endOfLeft = ringSize;
        auto endOfRight = isStereo ? ringSize * 2 : ringSize;

        waveformKernel.samples = samples;
        waveformKernel.firstLeft = static_cast<unsigned>(endOfLeft - size);
        waveformKernel.firstRight = static_cast<unsigned>(endOfRight - size);
        dispatchInOrder(pass, waveformKernel, size);

        shortTransform.encode(pass, samples, endOfLeft, endOfRight);

        if (hasLongTransform())
            longTransform.encode(pass, samples, endOfLeft, endOfRight);

        hasNewSamples = false;
    }

    const eacp::GPU::Buffer& uploadSamples(bool isStereo)
    {
        auto& upload = uploads[static_cast<std::size_t>(nextUpload)];
        auto frame = device.frameIndex();
        auto isFree = frame >= upload.firstFreeFrame;

        upload.write(left, 0, isFree);

        if (isStereo)
            upload.write(right, ringSize, isFree);

        upload.firstFreeFrame = frame + eacp::GPU::StreamingBuffers::framesInFlight;
        nextUpload = (nextUpload + 1) % numUploads;
        return upload.samples;
    }

    void encodeLevels(eacp::GPU::ComputePass& pass, double deltaSeconds)
    {
        auto range = options.maxDecibels - options.minDecibels;

        targetsKernel.shortLeft = shortTransform.getLeft();
        targetsKernel.shortRight = shortTransform.getRight();
        targetsKernel.longLeft = getLongTransform().getLeft();
        targetsKernel.longRight = getLongTransform().getRight();
        targetsKernel.firstEdge = getShortBin(options.minFrequency);
        targetsKernel.tiltPerOctave =
            static_cast<float>(options.tiltDecibelsPerOctave);
        targetsKernel.minDecibels = static_cast<float>(options.minDecibels);
        targetsKernel.levelsPerDecibel = static_cast<float>(1.0 / range);
        dispatchInOrder(pass, targetsKernel, numBands);

        levelsKernel.attackKept =
            getKeptProportion(deltaSeconds, options.attackSeconds);
        levelsKernel.releaseKept =
            getKeptProportion(deltaSeconds, options.releaseSeconds);
        levelsKernel.deltaSeconds = static_cast<float>(deltaSeconds);
        levelsKernel.holdSeconds = static_cast<float>(options.peakHoldSeconds);
        levelsKernel.peakFallPerSecond =
            static_cast<float>(options.peakFallDecibelsPerSecond / range);
        dispatchInOrder(pass, levelsKernel, numBands);
    }

    void encodeHistory(eacp::GPU::ComputePass& pass, double deltaSeconds)
    {
        auto numStarted =
            historyClock.advance(deltaSeconds, options.historyRowSeconds, numRows);
        auto numToWrite = std::max(1, numStarted);
        auto firstRow = historyClock.getNewestRow() + numRows - numToWrite + 1;

        historyKernel.firstRow = static_cast<unsigned>(firstRow % numRows);
        dispatchInOrder(pass, historyKernel, numBands * numToWrite);
    }

    void encodeOnsets(eacp::GPU::ComputePass& pass, double deltaSeconds)
    {
        fluxKernel.leftMagnitudes = shortTransform.getLeft();
        fluxKernel.rightMagnitudes = shortTransform.getRight();
        fluxKernel.firstEdge = getShortBin(lowestOnsetFrequency);
        fluxKernel.pastKept = getKeptProportion(deltaSeconds, fluxPastSeconds);
        dispatchInOrder(pass, fluxKernel, numFluxBands);

        onsetKernel.deltaSeconds = static_cast<float>(deltaSeconds);
        onsetKernel.pulseKept = getKeptProportion(deltaSeconds, pulseSeconds);
        onsetKernel.typicalKept =
            getKeptProportion(deltaSeconds, typicalRiseSeconds);
        dispatchInOrder(pass, onsetKernel, 1);
    }

    float getShortBin(double frequency) const noexcept
    {
        return static_cast<float>(frequency * size / sampleRate);
    }

    static constexpr auto numFluxBands = Detail::GPUSpectrumFluxKernel::numFluxBands;

    GPUSpectrumOptions options;
    eacp::GPU::Device& device;
    int size = 0;
    int ringSize = 0;
    int numBands = 0;
    int numRows = 0;
    bool valid = false;

    SampleRing left;
    SampleRing right;
    int numStereoSamplesLeft = 0;
    double sampleRate = 48000.0;
    bool hasNewSamples = true;

    StereoTransform shortTransform;
    StereoTransform longTransform;
    std::array<SampleUpload, numUploads> uploads {
        SampleUpload {device, ringSize * 2},
        SampleUpload {device, ringSize * 2},
        SampleUpload {device, ringSize * 2},
        SampleUpload {device, ringSize * 2}};
    int nextUpload = 0;
    HistoryClock historyClock;

    eacp::GPU::Buffer waveform;
    eacp::GPU::Buffer stereoWaveform;
    eacp::GPU::Buffer targets;
    eacp::GPU::Buffer levels;
    eacp::GPU::Buffer stereoLevels;
    eacp::GPU::Buffer peaks;
    eacp::GPU::Buffer peakAges;
    eacp::GPU::Buffer history;
    eacp::GPU::Buffer energies;
    eacp::GPU::Buffer past;
    eacp::GPU::Buffer fluxes;
    eacp::GPU::Buffer onsets;

    Detail::GPUSpectrumWaveformKernel waveformKernel;
    Detail::GPUSpectrumTargetsKernel targetsKernel;
    Detail::GPUSpectrumLevelsKernel levelsKernel;
    Detail::GPUSpectrumHistoryKernel historyKernel;
    Detail::GPUSpectrumEnergiesKernel energiesKernel;
    Detail::GPUSpectrumFluxKernel fluxKernel;
    Detail::GPUSpectrumOnsetKernel onsetKernel;
};

static_assert(GPUSpectrumAnalyzer::numEnergies
              == Detail::GPUSpectrumEnergiesKernel::numEnergies);
static_assert(GPUSpectrumAnalyzer::numOnsetValues
              < Detail::GPUSpectrumOnsetKernel::numValues);

bool GPUSpectrumOptions::isValid() const noexcept
{
    return GPUFFT::isSupportedSize(fftSize)
           && (bassFftSize <= fftSize || GPUFFT::isSupportedSize(bassFftSize))
           && std::isfinite(bassCrossoverFrequency) && bassCrossoverFrequency > 0.0
           && isCount(numBands) && isCount(numHistoryRows) && minFrequency > 0.0
           && isRange(minFrequency, maxFrequency)
           && isDecibelRange(minDecibels, maxDecibels)
           && std::isfinite(tiltDecibelsPerOctave) && isNonNegative(attackSeconds)
           && isNonNegative(releaseSeconds) && isNonNegative(peakHoldSeconds)
           && isNonNegative(peakFallDecibelsPerSecond)
           && isNonNegative(historyRowSeconds);
}

GPUSpectrumAnalyzer::GPUSpectrumAnalyzer(const GPUSpectrumOptions& optionsToUse,
                                         eacp::GPU::Device& device)
    : native(std::make_unique<Native>(optionsToUse, device))
{
}

GPUSpectrumAnalyzer::~GPUSpectrumAnalyzer() = default;

bool GPUSpectrumAnalyzer::isValid() const noexcept
{
    return native->valid;
}

const GPUSpectrumOptions& GPUSpectrumAnalyzer::getOptions() const noexcept
{
    return native->options;
}

void GPUSpectrumAnalyzer::setAttackSeconds(double seconds) noexcept
{
    setIfNonNegative(native->options.attackSeconds, seconds);
}

void GPUSpectrumAnalyzer::setReleaseSeconds(double seconds) noexcept
{
    setIfNonNegative(native->options.releaseSeconds, seconds);
}

void GPUSpectrumAnalyzer::setTiltDecibelsPerOctave(double decibels) noexcept
{
    if (std::isfinite(decibels))
        native->options.tiltDecibelsPerOctave = decibels;
}

void GPUSpectrumAnalyzer::setDecibelRange(double minDecibels,
                                          double maxDecibels) noexcept
{
    if (!isDecibelRange(minDecibels, maxDecibels))
        return;

    native->options.minDecibels = minDecibels;
    native->options.maxDecibels = maxDecibels;
}

void GPUSpectrumAnalyzer::setPeakHoldSeconds(double seconds) noexcept
{
    setIfNonNegative(native->options.peakHoldSeconds, seconds);
}

void GPUSpectrumAnalyzer::setPeakFallDecibelsPerSecond(double decibels) noexcept
{
    setIfNonNegative(native->options.peakFallDecibelsPerSecond, decibels);
}

double GPUSpectrumAnalyzer::getBandFrequency(int band) const noexcept
{
    return native->options.isValid() ? native->getBandFrequency(band) : 0.0;
}

void GPUSpectrumAnalyzer::addSamples(ConstChannel monoSamples,
                                     double sampleRate) noexcept
{
    if (!isValid() || !std::isfinite(sampleRate) || sampleRate <= 0.0)
        return;

    native->setSampleRate(sampleRate);
    native->addMono(monoSamples);
}

void GPUSpectrumAnalyzer::addSamples(ConstChannel leftSamples,
                                     ConstChannel rightSamples,
                                     double sampleRate) noexcept
{
    if (!isValid() || !std::isfinite(sampleRate) || sampleRate <= 0.0)
        return;

    native->setSampleRate(sampleRate);
    native->addStereo(leftSamples, rightSamples);
}

void GPUSpectrumAnalyzer::encode(eacp::GPU::ComputePass& pass, double deltaSeconds)
{
    if (isValid())
        native->encode(pass, isNonNegative(deltaSeconds) ? deltaSeconds : 0.0);
}

const eacp::GPU::Buffer& GPUSpectrumAnalyzer::getLevels() const noexcept
{
    return native->levels;
}

const eacp::GPU::Buffer& GPUSpectrumAnalyzer::getPeaks() const noexcept
{
    return native->peaks;
}

const eacp::GPU::Buffer& GPUSpectrumAnalyzer::getStereoLevels() const noexcept
{
    return native->stereoLevels;
}

const eacp::GPU::Buffer& GPUSpectrumAnalyzer::getHistory() const noexcept
{
    return native->history;
}

int GPUSpectrumAnalyzer::getNewestHistoryRow() const noexcept
{
    return native->historyClock.getNewestRow();
}

double GPUSpectrumAnalyzer::getHistoryRowProgress() const noexcept
{
    return native->historyClock.getProgress(native->options.historyRowSeconds);
}

const eacp::GPU::Buffer& GPUSpectrumAnalyzer::getWaveform() const noexcept
{
    return native->waveform;
}

const eacp::GPU::Buffer& GPUSpectrumAnalyzer::getStereoWaveform() const noexcept
{
    return native->stereoWaveform;
}

const eacp::GPU::Buffer& GPUSpectrumAnalyzer::getEnergies() const noexcept
{
    return native->energies;
}

const eacp::GPU::Buffer& GPUSpectrumAnalyzer::getOnsets() const noexcept
{
    return native->onsets;
}

} // namespace ShaderVST
