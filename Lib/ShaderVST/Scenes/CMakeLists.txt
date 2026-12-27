if (NOT EACP_HAS_GPU)
    return()
endif ()

add_library(shadervst-scenes STATIC Registry.cpp)
target_link_libraries(shadervst-scenes PUBLIC shadervst-render)
set_default_target_setting(shadervst-scenes)

# For Scenes/<Name>/CMakeLists.txt: shadervst_add_scene(<Name> SOURCES a.cpp b.cpp
# [LIBRARIES another-library]). The target is shadervst-scene-<Name>.
#
# Every link is PUBLIC: a library's embedded files are registered by a source that
# the final binary compiles, which PRIVATE would hide from it.
function(shadervst_add_scene name)
    cmake_parse_arguments(PARSE_ARGV 1 ARG "" "" "SOURCES;LIBRARIES")

    set(target shadervst-scene-${name})
    add_library(${target} STATIC ${ARG_SOURCES})
    target_link_libraries(${target} PUBLIC shadervst-render ${ARG_LIBRARIES})
    set_default_target_setting(${target})

    target_link_libraries(shadervst-scenes PUBLIC ${target})
endfunction()

file(GLOB scene_lists
        CONFIGURE_DEPENDS
        RELATIVE "${CMAKE_CURRENT_SOURCE_DIR}"
        "*/CMakeLists.txt")

foreach (scene_list IN LISTS scene_lists)
    get_filename_component(scene "${scene_list}" DIRECTORY)
    add_subdirectory("${scene}")
endforeach ()
