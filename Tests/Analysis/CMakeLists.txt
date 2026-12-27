if (NOT TARGET shadervst-analysis)
    return()
endif ()

nano_add_executable(ShaderVSTAnalysisTests
        SOURCES GPUSpectrumAnalyzerTests.cpp
        TARGETS shadervst-analysis eacp-test-support)
set_default_target_setting(ShaderVSTAnalysisTests)
