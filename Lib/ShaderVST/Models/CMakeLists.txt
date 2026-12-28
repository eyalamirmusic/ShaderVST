if (NOT TARGET eacp-models-render)
    return()
endif ()

add_library(shadervst-models STATIC
        ModelStage.cpp
        ModelUpload.cpp
        RepeatedNodes.cpp
        StageAssets.cpp
        StageLoading.cpp
        StageLook.cpp
        StageVariants.cpp
        StageWarmUp.cpp)

target_include_directories(shadervst-models PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}/../..")
target_link_libraries(shadervst-models PUBLIC eacp-models-render)
set_default_target_setting(shadervst-models)

# Embedded, so a plug-in finds its models inside any host. A model is looked up
# by its file name (StageAssets.h).
set(stage_assets "${CMAKE_CURRENT_SOURCE_DIR}/../../../Assets")

eacp_models_bundle_assets(shadervst-models
        ALL_PLATFORMS
        DIRECTORY "${stage_assets}"
        FILES
        HiFi.glb
        Kinetic.glb
        NeonAlley.glb)
