#pragma once

#include "MovieFolder.h"
#include "MovieRender.h"
#include "PerformanceSession.h"

#include <eacp/Core/Utils/TemporaryFile.h>

#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace ShaderVST
{

// What the editors make movies with: the plugin's one render, and which recordings have a
// movie. Outlives the editors, so a render goes on without them, also while something is
// recorded. What goes wrong is reported by the PerformanceSession. Message thread only.
class MovieSession
{
public:
    // The recordings must outlive this.
    explicit MovieSession(PerformanceSession& recordingsToUse);

    MovieSession(const MovieSession&) = delete;
    MovieSession& operator=(const MovieSession&) = delete;

    // Does nothing while another movie is made, or if the recording's movie has this
    // format already. One of another format is replaced once the new one is finished.
    void start(const eacp::FilePath& recording, const MovieFormat& wantedFormat);

    // Leaves nothing behind but the movie that was there before, as an error does.
    void cancel();

    bool isMaking() const { return job != nullptr; }
    bool isMaking(const eacp::FilePath& recording) const;

    // From 0 to 1.
    double getProgress() const;

    // The latest that was finished of the recording, also while it is made again. Its
    // path is empty if there is none.
    FinishedMovie getMovie(const eacp::FilePath& recording) const;

    // False once somebody has deleted the file, which this then knows and reports.
    bool checkIsThere(const eacp::FilePath& recording);

    // With its movie, or the one that is being made of it. False if it is still there.
    bool deleteRecording(const eacp::FilePath& recording);

    // Returns its new path. The movie keeps its name, as a host's project may refer to
    // it. Throws std::runtime_error, with a message for the user.
    eacp::FilePath renameRecording(const eacp::FilePath& recording,
                                   const std::string& newName);

    void report(const std::string& problem) { recordings.report(problem); }
    void clearProblem() { recordings.clearProblem(); }

    using MoviesByPath = std::unordered_map<std::string, FinishedMovie>;

    // Any thread: it opens every file.
    static MoviesByPath findMoviesOf(const std::vector<ListedPerformance>& entries,
                                     const eacp::FilePath& folder);

    // What was found is ignored if anything has changed since the revision.
    int getRevision() const { return revision; }
    void setFound(MoviesByPath found, int foundAtRevision);

    const eacp::FilePath& getFolder() const { return folder; }

    // Only while no movie is made, and no editor is open.
    void setFolder(const eacp::FilePath& newFolder);

    // What the editors start movies with.
    const MovieFormat& getFormat() const { return format; }
    void setFormat(const MovieFormat& newFormat) { format = newFormat; }

private:
    struct Job
    {
        eacp::FilePath recording;
        RecordingId id;
        MovieFormat format;
        eacp::TemporaryFile file;

        // Goes first.
        std::unique_ptr<MovieRender> render;
    };

    void finish(const std::string& error);

    PerformanceSession& recordings;
    eacp::FilePath folder = getMovieFolder();
    MovieFormat format;
    MoviesByPath movies;
    int revision = 0;
    std::unique_ptr<Job> job;
};

} // namespace ShaderVST
