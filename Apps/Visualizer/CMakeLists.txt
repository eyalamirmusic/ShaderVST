# The plugin and its editor without describeModule(), for the tests to link.
add_library(shadervst-visualizer STATIC
        PlaceholderView.cpp
        VisualizerEditor.cpp
        VisualizerPlugin.cpp)

target_include_directories(shadervst-visualizer PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}/..")
target_link_libraries(shadervst-visualizer PUBLIC MakeASoundPluginUI eacp-gpu)
set_default_target_setting(shadervst-visualizer)

makeasound_add_plugin(ShaderVST
        FORMATS Standalone VST3 AU CLAP
        OUTPUT_NAME "ShaderVST"
        BUNDLE_ID com.eyalamir.shadervst
        COMPANY "Eyal Amir"
        VERSION ${PROJECT_VERSION}
        SOURCES VisualizerModule.cpp)

target_link_libraries(ShaderVST PUBLIC shadervst-visualizer)
