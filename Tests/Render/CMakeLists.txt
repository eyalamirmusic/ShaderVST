nano_add_executable(ShaderVSTControlsTests
        SOURCES ControlsTests.cpp
        TARGETS shadervst-controls)
set_default_target_setting(ShaderVSTControlsTests)

if (TARGET shadervst-render)
    nano_add_executable(ShaderVSTBandFollowerTests
            SOURCES BandFollowerTests.cpp
            TARGETS shadervst-render)
    set_default_target_setting(ShaderVSTBandFollowerTests)
endif ()

if (NOT TARGET shadervst-headless)
    return()
endif ()

nano_add_executable(ShaderVSTRenderTests
        SOURCES RenderTests.cpp
                SceneMemoryTests.cpp
                SurfaceTransparencyTests.cpp
                TransparencyTests.cpp
        TARGETS shadervst-headless)
set_default_target_setting(ShaderVSTRenderTests)
