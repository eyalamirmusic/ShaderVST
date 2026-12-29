nano_add_executable(ShaderVSTPerformanceTests
        SOURCES
        DecimatorTests.cpp
        PerformanceFileTests.cpp
        PerformanceRecorderTests.cpp
        SoundTimelineTests.cpp
        TARGETS shadervst-performance)
set_default_target_setting(ShaderVSTPerformanceTests)

# A limit on the size of files stands in for a full disk.
include(CheckSymbolExists)
check_symbol_exists(RLIMIT_FSIZE "sys/resource.h" SHADERVST_HAS_FILE_SIZE_LIMIT)

if (SHADERVST_HAS_FILE_SIZE_LIMIT)
    target_sources(ShaderVSTPerformanceTests PRIVATE FullDiskTests.cpp)
endif ()

if (TARGET shadervst-visualizer)
    nano_add_executable(ShaderVSTPluginPerformanceTests
            SOURCES PluginPerformanceTests.cpp
            TARGETS shadervst-visualizer)
    set_default_target_setting(ShaderVSTPluginPerformanceTests)
endif ()

if (NOT EACP_HAS_ALLOCATION_CHECKS)
    return()
endif ()

# It replaces malloc in the executable that links it, so its test has one of its own.
include("${MakeASound_SOURCE_DIR}/CMake/FindScopedMemoryAllocations.cmake")

nano_add_executable(ShaderVSTPerformanceRealtimeTests
        SOURCES PerformanceRealtimeTests.cpp
        TARGETS shadervst-performance AllocationsChecker)
set_default_target_setting(ShaderVSTPerformanceRealtimeTests)
