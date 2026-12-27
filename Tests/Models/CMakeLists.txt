if (NOT TARGET shadervst-models)
    return()
endif ()

nano_add_executable(ShaderVSTModelsTests
        SOURCES ModelStageTests.cpp
        TARGETS shadervst-models)
set_default_target_setting(ShaderVSTModelsTests)
