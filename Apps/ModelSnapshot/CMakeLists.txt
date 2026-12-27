if (NOT TARGET shadervst-models)
    return()
endif ()

add_executable(ShaderVSTModelSnapshot
        AgxDisplay.cpp
        Main.cpp
        SnapshotView.cpp)

target_link_libraries(ShaderVSTModelSnapshot PRIVATE shadervst-models)
set_default_target_setting(ShaderVSTModelSnapshot)
