find_package(NanoTest REQUIRED)

set(NANO_TEST_GROUP_BY PREFIX)

if (SHADERVST_ENABLE_APPS AND EACP_HAS_GPU)
    nano_add_executable(ShaderVSTPluginTests
            SOURCES VisualizerPluginTests.cpp
            TARGETS shadervst-visualizer)
    set_default_target_setting(ShaderVSTPluginTests)
endif ()

# One suite per library: Tests/<Library>/ holds its sources and its CMakeLists.
file(GLOB suite_lists
        CONFIGURE_DEPENDS
        RELATIVE "${CMAKE_CURRENT_SOURCE_DIR}"
        "*/CMakeLists.txt")

foreach (suite_list IN LISTS suite_lists)
    get_filename_component(suite "${suite_list}" DIRECTORY)
    add_subdirectory("${suite}")
endforeach ()
