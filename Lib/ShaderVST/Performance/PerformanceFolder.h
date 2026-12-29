#pragma once

#include "PerformanceReader.h"

#include <ctime>

namespace ShaderVST
{

inline constexpr auto performanceExtension = std::string_view {".shadervst"};

// Where performances are kept until the user deletes them, inside the app's own data. The
// same for the app and for the plugin in any host, unless a host runs in a sandbox.
// Created with the first recording.
eacp::FilePath getPerformanceFolder();

// Such as "Spectrum 2026-12-28 14.20", in local time.
std::string makeRecordingName(std::string_view sceneName, std::time_t time);

struct ListedPerformance
{
    // Of a damaged file, only the path.
    PerformanceInfo info;

    // Why it cannot be opened, for the user, or empty.
    std::string problem;

    // By this or any other process. One that is neither this nor complete was cut short,
    // and can be used up to there.
    bool isBeingRecorded = false;
};

// The newest first, and damaged ones last. Any thread, and best not the message thread:
// it opens every file.
std::vector<ListedPerformance>
    listPerformances(const eacp::FilePath& folder = getPerformanceFolder());

// False if it is still there, as while it is being recorded, or is no performance's file.
bool deletePerformance(const eacp::FilePath& path);

// Returns its new path. Leaves out what no file may be called. Throws
// std::runtime_error, with a message for the user, if the name is taken or cannot be
// used, or while it is being recorded.
eacp::FilePath renamePerformance(const eacp::FilePath& path,
                                 const std::string& newName);

} // namespace ShaderVST
