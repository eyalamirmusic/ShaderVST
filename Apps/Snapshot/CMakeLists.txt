# Synthetic or recorded music through the renderer, without a window or a host. Tests link it too.
add_library(shadervst-headless STATIC
        HeadlessRenderer.cpp
        RecordedMusic.cpp
        SyntheticMusic.cpp)
target_include_directories(shadervst-headless PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/..")
target_link_libraries(shadervst-headless PUBLIC
        shadervst-scenes
        eacp-graphics
        MakeASoundFiles)
set_default_target_setting(shadervst-headless)

add_executable(ShaderVSTSnapshot Benchmark.cpp Main.cpp)
target_link_libraries(ShaderVSTSnapshot PRIVATE
        shadervst-headless
        shadervst-visualizer)
set_default_target_setting(ShaderVSTSnapshot)
