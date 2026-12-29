if (NOT TARGET shadervst-visualizer OR NOT EACP_HAS_CAPTURE)
    return()
endif ()

nano_add_executable(ShaderVSTEditorRecordingTests
        SOURCES EditorRecordingTests.cpp MovieTests.cpp RecordingsListTests.cpp
        TARGETS shadervst-visualizer eacp-video)
set_default_target_setting(ShaderVSTEditorRecordingTests)

# A limit on the size of files stands in for a full disk.
include(CheckSymbolExists)
check_symbol_exists(RLIMIT_FSIZE "sys/resource.h" SHADERVST_HAS_FILE_SIZE_LIMIT)

if (SHADERVST_HAS_FILE_SIZE_LIMIT)
    target_sources(ShaderVSTEditorRecordingTests PRIVATE FullDiskTests.cpp)
endif ()
