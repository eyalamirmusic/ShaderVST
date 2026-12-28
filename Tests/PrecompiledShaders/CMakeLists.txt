if (NOT TARGET shadervst-headless OR NOT TARGET shadervst-visualizer)
    return()
endif ()

# A process of its own: the device keeps every shader it has loaded, so one that another
# test drew first would go unseen.
nano_add_executable(ShaderVSTPrecompiledShaderTests
        SOURCES PrecompiledShaderTests.cpp ShaderLoads.cpp
        TARGETS shadervst-headless shadervst-visualizer
        PROPERTIES SKIP_REGULAR_EXPRESSION "NOT CHECKED")
set_default_target_setting(ShaderVSTPrecompiledShaderTests)

# The tool that eacp_add_precompiled_shaders makes, unless precompiling is off.
target_compile_definitions(ShaderVSTPrecompiledShaderTests PRIVATE
        SHADERVST_SHADERS_ARE_PRECOMPILED=$<TARGET_EXISTS:shadervst-scenes-shaders>)
