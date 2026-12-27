if (NOT EACP_HAS_GPU)
    return()
endif ()

add_library(shadervst-render STATIC
        AnalysisControls.cpp
        BandFollower.cpp
        LookControls.cpp
        Loudness.cpp
        Palette.cpp
        PostProcess.cpp
        Renderer.cpp
        Scene.cpp)

target_include_directories(shadervst-render PUBLIC "${PROJECT_SOURCE_DIR}/Lib")
target_link_libraries(shadervst-render PUBLIC shadervst-analysis shadervst-controls MakeASoundGPU)
set_default_target_setting(shadervst-render)
