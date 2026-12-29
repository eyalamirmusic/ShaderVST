add_library(shadervst-performance STATIC
        BlockFeed.cpp
        ChangeClock.cpp
        Decimator.cpp
        PerformanceFile.cpp
        PerformanceFolder.cpp
        PerformanceReader.cpp
        PerformanceRecorder.cpp
        PerformanceWriter.cpp
        RecordingLock.cpp
        SoundTimeline.cpp)

target_include_directories(shadervst-performance PUBLIC "${PROJECT_SOURCE_DIR}/Lib")

# Only for its lock between processes.
target_link_libraries(shadervst-performance PUBLIC eacp-core PRIVATE eacp-network)
set_default_target_setting(shadervst-performance)
