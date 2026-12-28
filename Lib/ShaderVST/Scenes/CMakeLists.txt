if (NOT EACP_HAS_GPU)
    return()
endif ()

add_library(shadervst-scenes STATIC Registry.cpp)
target_link_libraries(shadervst-scenes PUBLIC shadervst-render)
set_default_target_setting(shadervst-scenes)

# shadervst_precompile_shaders(SOURCES a.cpp [LINK library-its-shaders-need]).
#
# Has the one tool, made below, compile the shaders of these sources at build time.
# Each has an EACP_SHADER_SET(), which belongs to no library, or is code of the scene
# that a set calls. Can be called from any folder, also after the tool is made, which
# reads the two properties at generate time.
function(shadervst_precompile_shaders)
    cmake_parse_arguments(PARSE_ARGV 0 ARG "" "" "SOURCES;LINK")

    foreach (source IN LISTS ARG_SOURCES)
        cmake_path(ABSOLUTE_PATH source NORMALIZE)
        set_property(TARGET shadervst-scenes APPEND PROPERTY
                SHADERVST_SHADER_SETS "${source}")
    endforeach ()

    set_property(TARGET shadervst-scenes APPEND PROPERTY
            SHADERVST_SHADER_LIBRARIES ${ARG_LINK})
endfunction()

# For Scenes/<Name>/CMakeLists.txt: shadervst_add_scene(<Name> SOURCES a.cpp b.cpp
# [LIBRARIES another-library] [SHADER_SETS c.cpp]). The target is
# shadervst-scene-<Name>. SHADER_SETS go to shadervst_precompile_shaders().
#
# Every link is PUBLIC: a library's embedded files are registered by a source that
# the final binary compiles, which PRIVATE would hide from it.
function(shadervst_add_scene name)
    cmake_parse_arguments(PARSE_ARGV 1 ARG "" "" "SOURCES;LIBRARIES;SHADER_SETS")

    set(target shadervst-scene-${name})
    add_library(${target} STATIC ${ARG_SOURCES})
    target_link_libraries(${target} PUBLIC shadervst-render ${ARG_LIBRARIES})
    set_default_target_setting(${target})
    target_link_libraries(shadervst-scenes PUBLIC ${target})

    shadervst_precompile_shaders(
            SOURCES ${ARG_SHADER_SETS}
            LINK ${ARG_LIBRARIES})
endfunction()

file(GLOB scene_lists
        CONFIGURE_DEPENDS
        RELATIVE "${CMAKE_CURRENT_SOURCE_DIR}"
        "*/CMakeLists.txt")

foreach (scene_list IN LISTS scene_lists)
    get_filename_component(scene "${scene_list}" DIRECTORY)
    add_subdirectory("${scene}")
endforeach ()

shadervst_precompile_shaders(
        SOURCES
        ../Analysis/AnalysisShaderSet.cpp
        ../Render/RenderShaderSet.cpp
        LINK
        shadervst-render)

# The only call, so that there is one tool, shadervst-scenes-shaders. It must not link
# shadervst-scenes, which embeds what it compiles.
eacp_add_precompiled_shaders(shadervst-scenes
        SOURCES $<TARGET_PROPERTY:shadervst-scenes,SHADERVST_SHADER_SETS>
        LINK $<TARGET_PROPERTY:shadervst-scenes,SHADERVST_SHADER_LIBRARIES>)
