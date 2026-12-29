#pragma once

#include <eacp/Core/Utils/FilePath.h>

#include <cstdint>
#include <optional>
#include <string>
#include <unordered_map>

namespace ShaderVST
{

// Finished movies are kept in one folder, which several processes may share. Each ends
// with a mark that names its recording by what is in it, so that it is found whatever
// either file is called, and never offered for another recording or before it is whole.
// Any thread.

// Beside the performances, and created with the first movie.
eacp::FilePath getMovieFolder();

using RecordingId = std::uint64_t;

// The same for a copy, or under another name. Reads only the ends of the file. Empty if
// it cannot be read.
std::optional<RecordingId> getRecordingId(const eacp::FilePath& performance);

using MoviesByRecording = std::unordered_map<RecordingId, eacp::FilePath>;
MoviesByRecording findMovies(const eacp::FilePath& folder);

// Where the recording is now, also if it was renamed since it was at this path. Empty if
// it is gone.
eacp::FilePath findRecording(const eacp::FilePath& lastPath, RecordingId recording);

// Marks a movie that was made in the folder and moves it to a readable name. Returns
// where it is, or where another instance's movie of the same recording is, which then
// stays: a host may have it open. Throws std::runtime_error, with a message for the user.
eacp::FilePath keepMovie(const eacp::FilePath& made,
                         const eacp::FilePath& folder,
                         RecordingId recording,
                         const std::string& name);

// False if one is still there.
bool deleteMovies(const eacp::FilePath& folder, RecordingId recording);

// What a crash left half-made.
void removeAbandonedMovies(const eacp::FilePath& folder);

} // namespace ShaderVST
