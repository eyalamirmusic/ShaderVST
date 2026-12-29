#pragma once

#include <ShaderVST/Performance/PerformanceRecorder.h>

#include <eacp/Core/Threads/AsyncScope.h>
#include <eacp/Core/Threads/Timer.h>

#include <functional>
#include <optional>
#include <string>

namespace ShaderVST
{

// What the editors record with: the plugin's one recording, and the last one it saved.
// Outlives the editors, and keeps a recording that ends early also while none is open.
// Message thread only.
class PerformanceSession
{
public:
    // Starts the recorder with a file in this folder. May throw std::runtime_error, with
    // a message for the user.
    using Start = std::function<void(const eacp::FilePath& folder)>;

    // The recorder must outlive this.
    PerformanceSession(PerformanceRecorder& recorderToUse, Start startToUse);

    PerformanceSession(const PerformanceSession&) = delete;
    PerformanceSession& operator=(const PerformanceSession&) = delete;

    bool isRecording() const;
    double getElapsedSeconds() const;

    // Does nothing while recording. See getProblem() if it fails.
    void start();

    // Keeps the recording.
    void stop();

    // For when the host changes its audio format or the disk is full. A timer calls this
    // too, but some hosts run no event loop while no editor is open.
    void stopIfInterrupted();

    // The recording that stopped last, until the next one starts or it is dismissed.
    const std::optional<PerformanceInfo>& getSaved() const { return saved; }
    void dismissSaved();

    // A message for the user on why there is no recording, or why it ended, or what was
    // reported, or empty.
    const std::string& getProblem() const { return problem; }

    // Of a movie that could not be made, saved or dragged. Kept until a recording that
    // runs has stopped.
    void report(const std::string& newProblem) { problem = newProblem; }
    void clearProblem();

    const eacp::FilePath& getFolder() const { return folder; }

    // Only while nothing is recorded, and no editor is open.
    void setFolder(const eacp::FilePath& newFolder);

private:
    PerformanceRecorder& recorder;
    Start startRecorder;
    eacp::FilePath folder = getPerformanceFolder();

    std::optional<PerformanceInfo> saved;
    std::string problem;

    std::optional<eacp::Threads::Timer> watch;
    eacp::Threads::AsyncScope async;
};

} // namespace ShaderVST
