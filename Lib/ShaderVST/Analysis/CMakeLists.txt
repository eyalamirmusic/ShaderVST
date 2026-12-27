set(CMAKE_FOLDER Lib/Analysis)

if (NOT TARGET MakeASoundGPU)
    message(STATUS "shadervst-analysis skipped (MakeASoundGPU not built)")
    return()
endif ()

add_library(shadervst-analysis STATIC GPUSpectrumAnalyzer.cpp)

target_include_directories(shadervst-analysis PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/../..")
target_link_libraries(shadervst-analysis PUBLIC MakeASoundGPU eacp-gpu)
set_default_target_setting(shadervst-analysis)
