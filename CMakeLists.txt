cmake_minimum_required(VERSION 3.31)

project(ShaderVST VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)

if (APPLE)
    enable_language(OBJCXX)
    set(CMAKE_XCODE_ATTRIBUTE_CLANG_LINK_OBJC_RUNTIME NO)
endif ()

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/CMake")

option(SHADERVST_ENABLE_APPS "Build the plugin and the standalone app"
        ${PROJECT_IS_TOP_LEVEL})
option(SHADERVST_ENABLE_TESTS "Build the tests" ${PROJECT_IS_TOP_LEVEL})

# eacp first, so MakeASound and EACPModels share this one copy.
find_package(eacp REQUIRED)

# Also sets the macOS deployment target, unless one was given.
if (PROJECT_IS_TOP_LEVEL)
    eacp_default_setup()
endif ()

find_package(MakeASound REQUIRED)
find_package(EACPModels REQUIRED)

add_subdirectory(Lib/ShaderVST)

if (SHADERVST_ENABLE_APPS AND EACP_HAS_GPU)
    add_subdirectory(Apps/Visualizer)
    add_subdirectory(Apps/Snapshot)
    add_subdirectory(Apps/ModelSnapshot)
endif ()

if (SHADERVST_ENABLE_TESTS)
    enable_testing()
    add_subdirectory(Tests)
endif ()
