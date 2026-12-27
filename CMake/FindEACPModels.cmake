include(CPM)

# -DCPM_EACPModels_SOURCE=<path> uses a local checkout.
CPMAddPackage(
        NAME EACPModels
        GITHUB_REPOSITORY eyalamirmusic/eacpmodels
        GIT_TAG main
        EXCLUDE_FROM_ALL YES
        OPTIONS
            "EACP_MODELS_BUILD_RENDER ON"
            "EACP_MODELS_ENABLE_EXAMPLES OFF"
            "EACP_MODELS_ENABLE_TESTS OFF")
