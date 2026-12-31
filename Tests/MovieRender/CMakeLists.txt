if (NOT TARGET shadervst-visualizer)
    return()
endif ()

nano_add_executable(ShaderVSTMovieRenderTests
        SOURCES PerformancePictureTests.cpp
        TARGETS shadervst-visualizer)
set_default_target_setting(ShaderVSTMovieRenderTests)

if (NOT EACP_HAS_CAPTURE)
    target_sources(ShaderVSTMovieRenderTests PRIVATE UnsupportedMovieTests.cpp)
    return()
endif ()

target_sources(ShaderVSTMovieRenderTests PRIVATE
        MovieRenderTests.cpp
        MovieWriterTests.cpp
        PerformanceSoundTests.cpp)
target_link_libraries(ShaderVSTMovieRenderTests PRIVATE eacp-video)

# A limit on the size of files stands in for a full disk.
include(CheckSymbolExists)
check_symbol_exists(RLIMIT_FSIZE "sys/resource.h" SHADERVST_HAS_FILE_SIZE_LIMIT)

if (SHADERVST_HAS_FILE_SIZE_LIMIT)
    target_sources(ShaderVSTMovieRenderTests PRIVATE FullDiskTests.cpp)
endif ()

# eacp decodes no sound.
find_library(SHADERVST_AV_FOUNDATION AVFoundation)
mark_as_advanced(SHADERVST_AV_FOUNDATION)

if (SHADERVST_AV_FOUNDATION)
    target_sources(ShaderVSTMovieRenderTests PRIVATE
            MovieSound.mm
            MovieSoundTests.cpp
            SoundEdit.cpp
            TransparentMovieTests.cpp)
    target_link_libraries(ShaderVSTMovieRenderTests PRIVATE
            "${SHADERVST_AV_FOUNDATION}"
            "-framework CoreMedia"
            "-framework Foundation")
endif ()
