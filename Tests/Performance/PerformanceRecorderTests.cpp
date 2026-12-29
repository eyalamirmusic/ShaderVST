#include "PerformanceHelpers.h"

#include <eacp/Core/Utils/Time.h>

#include <NanoTest/NanoTest.h>

#include <algorithm>
#include <cmath>

using namespace nano;
using namespace ShaderVST;

namespace
{
void sleepFor(int milliseconds)
{
    eacp::Time::sleep(eacp::Time::MS {milliseconds});
}

PerformanceOptions getOptions(const TestFolder& folder,
                              const RecordedAudioFormat& format = {})
{
    return {.folder = folder.folder.path(),
            .name = "Take",
            .format = format,
            .clock = TestClock::now};
}

void push(PerformanceRecorder& recorder,
          const PlanarAudio& audio,
          const RecordedAudioFormat& format,
          int start,
          int numFrames)
{
    recorder.pushAudio(getPointers(audio, start).data(), format, numFrames);
}

void pushAll(PerformanceRecorder& recorder,
             const PlanarAudio& audio,
             const RecordedAudioFormat& format)
{
    push(recorder, audio, format, 0, static_cast<int>(audio.front().size()));
}

// Plays in step with the clock, a block of 5 ms at a time, and says after each how many
// frames came before it.
template <typename Function>
void play(PerformanceRecorder& recorder,
          const PlanarAudio& audio,
          Function&& afterBlock)
{
    constexpr auto blockSize = 240;

    auto numFrames = static_cast<int>(audio.front().size());

    for (auto start = 0; start + blockSize <= numFrames; start += blockSize)
    {
        push(recorder, audio, {}, start, blockSize);
        afterBlock(start);
        TestClock::advance(blockSize / 48000.0);
    }
}

// The first with this value of the knob, or -1.
std::int64_t findChange(PerformanceReader& reader, float value)
{
    for (auto frame = std::int64_t {0}; frame <= reader.getInfo().numFrames; ++frame)
        if (reader.getControls(frame)[TestControls::knob].value == value)
            return frame;

    return -1;
}

// Holds up the thread that writes, as a slow disk does, once the knob was turned.
struct SlowControls final : TestControls
{
    std::string getText(int index, float value) const override
    {
        if (index == knob && value > 0.f)
        {
            isWriterWaiting = true;
            isReleased.wait(false);
        }

        return TestControls::getText(index, value);
    }

    void release()
    {
        isReleased = true;
        isReleased.notify_all();
    }

    mutable std::atomic<bool> isWriterWaiting {false};
    std::atomic<bool> isReleased {false};
};
} // namespace

auto tExact = test("PerformanceRecorder/keepsEveryBitOfTheAudio") = []
{
    for (auto sampleRate: {44100.0, 48000.0, 96000.0})
        for (auto numChannels: {1, 2})
        {
            auto folder = TestFolder {};
            auto format = RecordedAudioFormat {sampleRate, numChannels};
            auto numFrames = static_cast<int>(sampleRate);
            auto audio = makeNoise(numChannels, numFrames);
            auto controls = TestControls {};
            auto random = std::mt19937 {7};
            auto recorder = PerformanceRecorder {};
            recorder.start(getOptions(folder, format), controls);

            for (auto start = 0; start < numFrames;)
            {
                auto size = std::uniform_int_distribution {1, 1999}(random);
                size = std::min(size, numFrames - start);
                push(recorder, audio, format, start, size);
                start += size;
            }

            check(recorder.getDroppedFrames() == 0);
            auto info = recorder.stop();
            check(info && info->isComplete && info->format == format);
            check(info->numFrames >= numFrames);

            auto reader = PerformanceReader {info->path};
            auto recorded = readAudio(reader, 0, static_cast<int>(info->numFrames));
            check(isSameAudio(audio, recorded));
            check(reader.getNumPreRollFrames() == 0);
        }
};

auto tPreRoll = test("PerformanceRecorder/keepsThePreRollApart") = []
{
    auto folder = TestFolder {};
    auto controls = TestControls {};
    auto preRoll = makeNoise(2, 20000, 1);
    auto audio = makeNoise(2, 5000, 2);
    auto options = getOptions(folder);
    options.readPreRoll = [&] { return preRoll; };

    auto recorder = PerformanceRecorder {};
    recorder.start(options, controls);
    pushAll(recorder, audio, {});

    auto reader = PerformanceReader {recorder.stop()->path};
    check(reader.getNumPreRollFrames() == 20000);
    check(reader.getInfo().numFrames >= 5000);
    check(reader.getInfo().numFrames < 48000);
    check(isSameAudio(preRoll, readAudio(reader, -20000, 20000)));
    check(isSameAudio(audio, readAudio(reader, 0, 5000)));
    check(isSilent(readAudio(reader, -20100, 100)));
};

auto tChanges = test("PerformanceRecorder/keepsChangesInStepWithTheAudio") = []
{
    auto folder = TestFolder {};
    auto controls = TestControls {};
    auto audio = makeNoise(2, 48000);
    auto recorder = PerformanceRecorder {};
    recorder.start(getOptions(folder), controls);

    auto framesOfChanges = std::vector<int> {};

    play(recorder,
         audio,
         [&](int frame)
         {
             if (frame % 4800 != 2400)
                 return;

             framesOfChanges.push_back(frame);
             auto count = static_cast<float>(framesOfChanges.size());
             controls.set(TestControls::knob, count);
             controls.set(TestControls::scene, std::fmod(count, 2.f));
             check(controls.waitUntilSeen());
         });

    auto reader = PerformanceReader {recorder.stop()->path};
    check(isSameAudio(audio, readAudio(reader, 0, 48000)));
    check(reader.getControls(0)[1] == RecordedControl {"look.knob", 0.f, ""});
    check(reader.getControls(0)[0] == RecordedControl {"scene", 0.f, "spectrum"});

    check(framesOfChanges.size() == 10);

    for (auto n = std::size_t {0}; n < framesOfChanges.size(); ++n)
    {
        auto frame = framesOfChanges[n];
        check(findChange(reader, static_cast<float>(n + 1)) == frame);

        auto isHifi = n % 2 == 0;
        check(reader.getControls(frame - 1)[0].text
              == (isHifi ? "spectrum" : "hifi"));
        check(reader.getControls(frame)[0].text == (isHifi ? "hifi" : "spectrum"));
    }
};

auto tSlowDisk = test("PerformanceRecorder/keepsEveryChangeWhileTheDiskIsSlow") = []
{
    constexpr auto numChanges = 5;
    constexpr auto blockSize = 4800;

    auto folder = TestFolder {};
    auto controls = SlowControls {};
    auto audio = makeNoise(2, numChanges * blockSize);
    auto recorder = PerformanceRecorder {};
    recorder.start(getOptions(folder), controls);
    auto isSeen = true;

    for (auto n = 1; n <= numChanges && isSeen; ++n)
    {
        push(recorder, audio, {}, (n - 1) * blockSize, blockSize);

        // The first change is written once sound comes after it.
        if (n == 2)
            check(waitUntil([&] { return controls.isWriterWaiting.load(); }));

        TestClock::advance(0.1);
        controls.set(TestControls::knob, static_cast<float>(n));
        isSeen = controls.waitUntilSeen();
        check(isSeen);
    }

    controls.release();
    auto reader = PerformanceReader {recorder.stop()->path};
    check(isSameAudio(audio, readAudio(reader, 0, numChanges * blockSize)));

    for (auto n = 1; n <= numChanges; ++n)
        check(findChange(reader, static_cast<float>(n)) == n * blockSize);
};

auto tRecordedGap = test("PerformanceRecorder/isSilentWhileNoAudioComes") = []
{
    auto folder = TestFolder {};
    auto controls = TestControls {};
    auto audio = makeNoise(2, 4800);
    auto recorder = PerformanceRecorder {};
    recorder.start(getOptions(folder), controls);

    pushAll(recorder, audio, {});
    TestClock::advance(0.3);
    controls.set(TestControls::knob, 1.f);
    check(controls.waitUntilSeen());
    TestClock::advance(0.3);
    pushAll(recorder, audio, {});

    auto info = *recorder.stop();
    auto reader = PerformanceReader {info.path};
    auto recorded = readAudio(reader, 0, static_cast<int>(info.numFrames));
    auto resumed = std::size_t {4800};

    while (resumed < recorded[0].size() && recorded[0][resumed] == 0.f)
        ++resumed;

    check(isSameAudio(audio, recorded));
    check(isSameAudio(audio, recorded, resumed));
    check(resumed == 28800);
    check(findChange(reader, 1.f) == 14400);
};

auto tNoAudio = test("PerformanceRecorder/recordsControlsWithoutAnyAudio") = []
{
    auto folder = TestFolder {};
    auto controls = TestControls {};
    auto recorder = PerformanceRecorder {};
    auto options = getOptions(folder);
    options.clock = PerformanceOptions {}.clock;
    recorder.start(options, controls);
    sleepFor(100);
    controls.set(TestControls::knob, 3.f);
    sleepFor(200);

    auto info = *recorder.stop();
    auto reader = PerformanceReader {info.path};
    check(info.getSeconds() >= 0.29);
    check(reader.getControls(reader.getFrame(0.05))[1].value == 0.f);
    check(reader.getControls(info.numFrames)[1].value == 3.f);
    check(isSilent(readAudio(reader, 0, static_cast<int>(info.numFrames))));
};

auto tFormat = test("PerformanceRecorder/endsWhenTheFormatChanges") = []
{
    for (auto& other: {RecordedAudioFormat {44100.0, 2}, {48000.0, 1}})
    {
        auto folder = TestFolder {};
        auto controls = TestControls {};
        auto audio = makeNoise(2, 9600);
        auto recorder = PerformanceRecorder {};
        recorder.start(getOptions(folder), controls);
        pushAll(recorder, audio, {});
        check(!recorder.isInterrupted());

        pushAll(recorder, audio, other);
        pushAll(recorder, audio, {});
        check(recorder.isInterrupted());
        check(recorder.isRecording());
        check(recorder.getProblem().empty());

        auto info = *recorder.stop();
        auto reader = PerformanceReader {info.path};
        check(info.isComplete);
        check(info.numFrames == 9600);
        check(isSameAudio(audio, readAudio(reader, 0, 9600)));
    }
};

auto tLifetime = test("PerformanceRecorder/keepsOrDiscardsItsFile") = []
{
    auto folder = TestFolder {};
    auto controls = TestControls {};
    auto recorder = PerformanceRecorder {};
    check(!recorder.stop());

    recorder.start(getOptions(folder), controls);
    check(folder.count() == 1);
    check(throwsError([&] { recorder.start(getOptions(folder), controls); }));
    recorder.discard();
    check(folder.count() == 0);
    check(!recorder.isRecording());

    {
        auto closing = PerformanceRecorder {};
        closing.start(getOptions(folder), controls);
    }

    recorder.start(getOptions(folder), controls);
    check(recorder.stop()->getName() == "Take(2)");

    auto listed = listPerformances(folder.folder.path());
    check(listed.size() == 2);
    check(std::ranges::all_of(listed,
                              [](const ListedPerformance& entry)
                              { return entry.info.isComplete; }));
};

auto tInUse = test("PerformanceFolder/leavesAloneWhatIsBeingRecorded") = []
{
    auto folder = TestFolder {};
    auto controls = TestControls {};
    auto recorder = PerformanceRecorder {};
    recorder.start(getOptions(folder), controls);

    auto listed = listPerformances(folder.folder.path());
    check(listed.size() == 1);
    check(listed.front().isBeingRecorded && !listed.front().info.isComplete);

    auto path = listed.front().info.path;
    check(!deletePerformance(path));
    check(throwsError([&] { renamePerformance(path, "Other"); }));
    check(eacp::Files::isFile(path));

    recorder.stop();
    check(!listPerformances(folder.folder.path()).front().isBeingRecorded);

    auto renamed = renamePerformance(path, "Other");
    check(renamed.stem() == "Other");
    check(!eacp::Files::exists(path));
    check(renamePerformance(renamed, "Other") == renamed);
    check(throwsError([&] { renamePerformance(renamed, " . "); }));
    check(deletePerformance(renamed));
    check(folder.count() == 0);
};

auto tRefusal = test("PerformanceRecorder/refusesWhatItCannotRecord") = []
{
    auto folder = TestFolder {};
    auto controls = TestControls {};
    auto recorder = PerformanceRecorder {};

    for (auto& format: {RecordedAudioFormat {48000.0, 3}, {0.0, 2}, {48000.0, 0}})
        check(throwsError(
            [&] { recorder.start(getOptions(folder, format), controls); }));

    // A file where the folder should be.
    eacp::Files::writeFile(folder / "file", "text");
    auto options = getOptions(folder);
    options.folder = folder / "file";
    check(throwsError([&] { recorder.start(options, controls); }));
    check(!recorder.isRecording());

    recorder.start(getOptions(folder), controls);
    recorder.discard();
};
