#include "../Common/FileSizeLimit.h"
#include "PerformanceHelpers.h"

#include <eacp/Core/Utils/Time.h>

#include <NanoTest/NanoTest.h>

using namespace nano;
using namespace ShaderVST;

auto tFullFromTheStart =
    test("PerformanceRecorder/leavesNothingIfItCannotStart") = []
{
    auto folder = TestFolder {};
    auto controls = TestControls {};
    auto recorder = PerformanceRecorder {};
    auto limit = FileSizeLimit {20};

    check(throwsError(
        [&]
        {
            recorder.start({.folder = folder.folder.path(), .name = "Take"},
                           controls);
        }));
    check(!recorder.isRecording());
    check(folder.count() == 0);
};

auto tFullDisk = test("PerformanceRecorder/reportsAFullDiskAndKeepsTheRest") = []
{
    auto folder = TestFolder {};
    auto controls = TestControls {};
    auto audio = makeNoise(2, 96000);
    auto recorder = PerformanceRecorder {};
    auto info = std::optional<PerformanceInfo> {};

    {
        auto limit = FileSizeLimit {300000};
        recorder.start({.folder = folder.folder.path(), .name = "Take"}, controls);
        recorder.pushAudio(getPointers(audio).data(), {}, 96000);

        for (auto n = 0; n < 1000 && !recorder.isInterrupted(); ++n)
            eacp::Time::sleep(eacp::Time::MS {5});

        check(recorder.isInterrupted());
        check(!recorder.getProblem().empty());
        info = recorder.stop();
    }

    check(!recorder.getProblem().empty());
    check(info && !info->isComplete);
    check(info->numFrames == 2 * 16384);

    auto reader = PerformanceReader {info->path};
    auto recorded = readAudio(reader, 0, 2 * 16384);
    audio[0].resize(recorded[0].size());
    audio[1].resize(recorded[1].size());
    check(isSameAudio(audio, recorded));

    recorder.start({.folder = folder.folder.path(), .name = "Take"}, controls);
    check(recorder.getProblem().empty());
    recorder.discard();
};
