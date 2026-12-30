# The plugin and its editor without describeModule(), for the tests to link.
add_library(shadervst-visualizer STATIC
        AnalysisFeed.cpp
        ArcKnob.cpp
        AudioTap.cpp
        ControlGrid.cpp
        ControlPanel.cpp
        ControlParam.cpp
        ExportPage.cpp
        MovieControls.cpp
        MovieFile.cpp
        MovieFolder.cpp
        MovieSession.cpp
        ParameterEdits.cpp
        PerformancePicture.cpp
        PerformanceSession.cpp
        RecordedParams.cpp
        RecordedScenes.cpp
        RecordingCard.cpp
        RecordingIndicator.cpp
        RecordingRow.cpp
        RecordingsList.cpp
        RecordingText.cpp
        VisualizerEditor.cpp
        VisualizerParams.cpp
        VisualizerPlugin.cpp
        VisualizerView.cpp)

# Without a GPU only the platform's own 2D drawing can show a message.
if (EACP_HAS_CONTEXT)
    target_sources(shadervst-visualizer PRIVATE FallbackMessage.cpp)
else ()
    target_sources(shadervst-visualizer PRIVATE FallbackMessage-Default.cpp)
endif ()

if (EACP_HAS_CAPTURE)
    target_sources(shadervst-visualizer PRIVATE
            MovieRender.cpp
            MovieWriter.cpp
            PerformanceSound.cpp
            SoundPackets.cpp)
    target_link_libraries(shadervst-visualizer PRIVATE eacp-video)
else ()
    target_sources(shadervst-visualizer PRIVATE MovieRender-Default.cpp)
endif ()

target_include_directories(shadervst-visualizer PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}/..")
target_link_libraries(shadervst-visualizer PUBLIC
        MakeASoundPluginUI
        eacp-ui
        shadervst-performance
        shadervst-scenes)
set_default_target_setting(shadervst-visualizer)

shadervst_precompile_shaders(SOURCES EditorShaderSet.cpp LINK eacp-ui)

makeasound_add_plugin(ShaderVST
        FORMATS Standalone VST3 AU CLAP
        OUTPUT_NAME "ShaderVST"
        BUNDLE_ID com.eyalamir.shadervst
        COMPANY "Eyal Amir"
        VERSION ${PROJECT_VERSION}
        SOURCES VisualizerModule.cpp)

target_link_libraries(ShaderVST PUBLIC shadervst-visualizer)
