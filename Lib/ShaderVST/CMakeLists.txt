# Analysis, Render, Scenes and Controls, each added once it has a CMakeLists.txt.
file(GLOB module_lists
        CONFIGURE_DEPENDS
        RELATIVE "${CMAKE_CURRENT_SOURCE_DIR}"
        "*/CMakeLists.txt")

foreach (module_list IN LISTS module_lists)
    get_filename_component(module "${module_list}" DIRECTORY)
    add_subdirectory("${module}")
endforeach ()
