#include "PerformanceSession.h"

#include <exception>
#include <utility>

namespace ShaderVST
{
namespace
{
constexpr auto watchInterval = eacp::Time::MS {250};
}

PerformanceSession::PerformanceSession(PerformanceRecorder& recorderToUse,
                                       Start startToUse)
    : recorder(recorderToUse)
    , startRecorder(std::move(startToUse))
{
}

bool PerformanceSession::isRecording() const
{
    return recorder.isRecording();
}

double PerformanceSession::getElapsedSeconds() const
{
    return recorder.getElapsedSeconds();
}

void PerformanceSession::start()
{
    if (isRecording())
        return;

    try
    {
        startRecorder(folder);
    }
    catch (const std::exception& error)
    {
        problem = error.what();
        return;
    }

    saved.reset();
    problem.clear();

    // Later, as stopping deletes the timer.
    watch.emplace(
        [this]
        {
            if (recorder.isInterrupted())
                async.call([this] { stopIfInterrupted(); });
        },
        watchInterval);
}

void PerformanceSession::stop()
{
    watch.reset();

    try
    {
        if (auto info = recorder.stop())
        {
            saved = std::move(info);

            if (auto newProblem = recorder.getProblem(); !newProblem.empty())
                problem = newProblem;
        }
    }
    catch (const std::exception& error)
    {
        problem = error.what();
    }
}

void PerformanceSession::stopIfInterrupted()
{
    if (recorder.isInterrupted())
        stop();
}

void PerformanceSession::dismissSaved()
{
    saved.reset();
}

void PerformanceSession::clearProblem()
{
    problem.clear();
}

void PerformanceSession::setFolder(const eacp::FilePath& newFolder)
{
    folder = newFolder;
}

} // namespace ShaderVST
