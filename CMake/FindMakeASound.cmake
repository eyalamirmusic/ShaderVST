include(CPM)

# A cache entry rather than a CPM option: makeasound_add_plugin reads it in the
# directory of the plugin.
option(MAKEASOUND_INSTALL_PLUGINS
        "Copy each built plug-in bundle into the user's plug-in folder" OFF)

# -DCPM_MakeASound_SOURCE=<path> uses a local checkout.
CPMAddPackage(
        NAME MakeASound
        GITHUB_REPOSITORY eyalamirmusic/MakeASound
        GIT_TAG develop
        EXCLUDE_FROM_ALL YES
        OPTIONS
            "MAKEASOUND_BUILD_ALL OFF"
            "MAKEASOUND_BUILD_PLUGIN ON"
            "MAKEASOUND_BUILD_CLAP ON"
            "MAKEASOUND_BUILD_AAX OFF")
