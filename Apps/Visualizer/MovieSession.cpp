#include "MovieSession.h"

#include <eacp/Core/Utils/Files.h>

#include <exception>
#include <utility>

namespace ShaderVST
{
namespace Files = eacp::Files;

MovieSession::MovieSession(PerformanceSession& recordingsToUse)
    : recordings(recordingsToUse)
{
}

void MovieSession::start(const eacp::FilePath& recording,
                         const MovieFormat& wantedFormat)
{
    if (isMaking())
        return;

    auto id = getRecordingId(recording);

    if (!id)
        return report("The recording could not be opened.");

    if (!Files::createDirectories(folder))
        return report("The folder for movies could not be created.");

    // Another instance may have made it.
    auto finished = findMovies(folder);

    if (auto found = finished.find(*id); found != finished.end())
    {
        movies[recording.str()] = found->second;
        ++revision;

        if (found->second.format == wantedFormat)
            return;
    }

    removeAbandonedMovies(folder);
    recordings.clearProblem();
    job = std::make_unique<Job>(
        recording,
        *id,
        wantedFormat,
        eacp::TemporaryFile {folder, wantedFormat.getExtension()});
    job->render = std::make_unique<MovieRender>(
        MovieOptions {.performance = recording,
                      .movie = job->file.path(),
                      .format = wantedFormat},
        [this](const std::string& error) { finish(error); });
}

void MovieSession::finish(const std::string& error)
{
    auto finished = std::exchange(job, nullptr);
    finished->render.reset();
    ++revision;

    if (!error.empty())
        return report(error);

    // Another instance may have renamed or deleted it.
    auto recording = findRecording(finished->recording, finished->id);

    if (recording.empty())
        return;

    try
    {
        auto movie = FinishedMovie {finished->file.path(), finished->format};
        movie.path = keepMovie(movie, folder, finished->id, recording.stem());
        movies[recording.str()] = movie;
    }
    catch (const std::exception& problem)
    {
        report(problem.what());
    }
}

void MovieSession::cancel()
{
    job.reset();
}

bool MovieSession::isMaking(const eacp::FilePath& recording) const
{
    return isMaking() && job->recording == recording;
}

double MovieSession::getProgress() const
{
    return isMaking() ? job->render->getProgress() : 0.0;
}

FinishedMovie MovieSession::getMovie(const eacp::FilePath& recording) const
{
    auto found = movies.find(recording.str());
    return found != movies.end() ? found->second : FinishedMovie {};
}

bool MovieSession::checkIsThere(const eacp::FilePath& recording)
{
    if (Files::isFile(getMovie(recording).path))
        return true;

    movies.erase(recording.str());
    ++revision;
    report("The movie is gone. Make it again.");
    return false;
}

bool MovieSession::deleteRecording(const eacp::FilePath& recording)
{
    if (isMaking(recording))
        cancel();

    auto id = getRecordingId(recording);

    if (!deletePerformance(recording))
        return false;

    movies.erase(recording.str());
    ++revision;

    // A copy of the recording shares the movie.
    if (id && findMovies(folder).contains(*id)
        && findRecording(recording, *id).empty() && !deleteMovies(folder, *id))
        report("The movie is in use and could not be deleted.");

    return true;
}

eacp::FilePath MovieSession::renameRecording(const eacp::FilePath& recording,
                                             const std::string& newName)
{
    auto newPath = renamePerformance(recording, newName);

    if (isMaking(recording))
        job->recording = newPath;

    if (auto movie = movies.extract(recording.str()))
    {
        movie.key() = newPath.str();
        movies.insert(std::move(movie));
    }

    ++revision;
    return newPath;
}

MovieSession::MoviesByPath
    MovieSession::findMoviesOf(const std::vector<ListedPerformance>& entries,
                               const eacp::FilePath& folder)
{
    auto finished = findMovies(folder);
    auto found = MoviesByPath {};

    if (finished.empty())
        return found;

    for (auto& entry: entries)
    {
        auto& path = entry.info.path;

        if (entry.isBeingRecorded || !entry.problem.empty())
            continue;

        if (auto id = getRecordingId(path); id && finished.contains(*id))
            found[path.str()] = finished[*id];
    }

    return found;
}

void MovieSession::setFound(MoviesByPath found, int foundAtRevision)
{
    if (foundAtRevision == revision)
        movies = std::move(found);
}

void MovieSession::setFolder(const eacp::FilePath& newFolder)
{
    folder = newFolder;
}

} // namespace ShaderVST
