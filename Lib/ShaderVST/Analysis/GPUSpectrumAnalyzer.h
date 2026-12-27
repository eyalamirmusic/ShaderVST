#pragma once

#include <MakeASound/Audio/Channel.h>

#include <eacp/GPU/GPU.h>

#include <memory>

namespace ShaderVST
{

struct GPUSpectrumOptions
{
    // False for an unsupported FFT size, an empty or infinite range, a count outside
    // 1 to 4096, a negative time or a minDecibels below -200.
    bool isValid() const noexcept;

    int fftSize = 4096;

    // Reads the bands below bassCrossoverFrequency, in Hz, fading into fftSize over an
    // octave. fftSize reads every band if this is not longer.
    int bassFftSize = 16384;
    double bassCrossoverFrequency = 200.0;

    // Spaced evenly in log frequency from minFrequency to maxFrequency, in Hz.
    int numBands = 128;
    double minFrequency = 20.0;
    double maxFrequency = 20000.0;

    // Levels 0 and 1. A full-scale sine on both channels reads 0 dB, plus the tilt.
    double minDecibels = -90.0;
    double maxDecibels = 0.0;

    // Added to the levels. 0 dB at GPUSpectrumAnalyzer::tiltPivotFrequency.
    double tiltDecibelsPerOctave = 4.5;

    // Time constants.
    double attackSeconds = 0.01;
    double releaseSeconds = 0.25;

    double peakHoldSeconds = 0.5;
    double peakFallDecibelsPerSecond = 12.0;

    int numHistoryRows = 128;

    // 0 starts a row on every encode.
    double historyRowSeconds = 1.0 / 60.0;
};

// Smoothed log-frequency bands of a live signal, in storage buffers for a render pass
// to draw. Used on the device's thread only.
class GPUSpectrumAnalyzer
{
public:
    static constexpr int numEnergies = 4;
    static constexpr double tiltPivotFrequency = 1000.0;

    // Indices into getOnsets().
    enum OnsetValue
    {
        onsetPulse,
        onsetBeatPhase,
        onsetAgeSeconds,
        onsetBeatSeconds,
        numOnsetValues
    };

    static constexpr double maxOnsetAgeSeconds = 60.0;

    // Allocates and compiles. The device must outlive it; after the device is restored
    // (GPUView::onDeviceRestored), make a new one.
    explicit GPUSpectrumAnalyzer(
        const GPUSpectrumOptions& optionsToUse = {},
        eacp::GPU::Device& device = eacp::GPU::Device::shared());
    ~GPUSpectrumAnalyzer();

    // False with invalid options or an invalid device.
    bool isValid() const noexcept;

    // Including what the setters below changed.
    const GPUSpectrumOptions& getOptions() const noexcept;

    // Take effect on the next encode, allocating nothing. A value that
    // GPUSpectrumOptions::isValid() would refuse is ignored.
    void setAttackSeconds(double seconds) noexcept;
    void setReleaseSeconds(double seconds) noexcept;
    void setTiltDecibelsPerOctave(double decibels) noexcept;
    void setDecibelRange(double minDecibels, double maxDecibels) noexcept;
    void setPeakHoldSeconds(double seconds) noexcept;
    void setPeakFallDecibelsPerSecond(double decibels) noexcept;

    // The geometric centre, in Hz.
    double getBandFrequency(int band) const noexcept;

    // Keep the last samples that the longer FFT needs. A new sample rate drops the
    // older ones. Non-finite samples become 0. Of channels that differ in length, the
    // longer one's end is dropped.
    void addSamples(MakeASound::ConstChannel monoSamples,
                    double sampleRate) noexcept;
    void addSamples(MakeASound::ConstChannel leftSamples,
                    MakeASound::ConstChannel rightSamples,
                    double sampleRate) noexcept;

    // Records the analysis of the latest samples, submitting nothing. Never waits for
    // the GPU when called once per Frame. Records nothing unless isValid().
    void encode(eacp::GPU::ComputePass& pass, double deltaSeconds);

    // numBands floats each, from 0 to 1 over the decibel range, of both channels' mean
    // power.
    const eacp::GPU::Buffer& getLevels() const noexcept;
    const eacp::GPU::Buffer& getPeaks() const noexcept;

    // numBands left levels, then numBands right levels, as getLevels().
    const eacp::GPU::Buffer& getStereoLevels() const noexcept;

    // numHistoryRows rows of numBands levels, at row * numBands + band.
    const eacp::GPU::Buffer& getHistory() const noexcept;

    // Older rows are at (newest + numHistoryRows - age) % numHistoryRows.
    int getNewestHistoryRow() const noexcept;

    // From 0 to 1: how far the newest row is through historyRowSeconds.
    double getHistoryRowProgress() const noexcept;

    // The last fftSize samples, unwindowed, oldest first: the channels' mean, and
    // left and right interleaved.
    const eacp::GPU::Buffer& getWaveform() const noexcept;
    const eacp::GPU::Buffer& getStereoWaveform() const noexcept;

    // The mean levels below 250 Hz, up to 4 kHz, above it, and of all bands.
    const eacp::GPU::Buffer& getEnergies() const noexcept;

    // numOnsetValues floats, of onsets between 30 and 150 Hz:
    // onsetPulse: 1 at an onset, decaying to 0.
    // onsetBeatPhase: from 0 at a beat up to 1 at the next; 0 while there is no beat.
    // onsetAgeSeconds: since the last onset, up to maxOnsetAgeSeconds.
    // onsetBeatSeconds: the time between beats; 0 while there is no beat.
    const eacp::GPU::Buffer& getOnsets() const noexcept;

private:
    struct Native;
    std::unique_ptr<Native> native;
};

} // namespace ShaderVST
