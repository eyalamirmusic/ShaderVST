if (NOT TARGET ShaderVSTPluginTests)
    return()
endif ()

target_sources(ShaderVSTPluginTests PRIVATE EditorTests.cpp ParameterTests.cpp)

if (NOT EACP_HAS_ALLOCATION_CHECKS)
    return()
endif ()

# MakeASound's module. The checker replaces malloc in the executable that links it, so
# the tests of process() have one of their own.
include("${MakeASound_SOURCE_DIR}/CMake/FindScopedMemoryAllocations.cmake")

nano_add_executable(ShaderVSTRealtimeTests
        SOURCES AllocationTests.cpp
        TARGETS shadervst-visualizer AllocationsChecker)
set_default_target_setting(ShaderVSTRealtimeTests)

# ShaderVST-MakeASoundAllocationTests: each format driven as a host drives it, with the
# heap banned on the audio thread.
makeasound_add_allocation_tests(ShaderVST)
