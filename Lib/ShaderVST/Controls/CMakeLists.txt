add_library(shadervst-controls STATIC
        Control.cpp
        ControlValues.cpp)

target_include_directories(shadervst-controls PUBLIC "${PROJECT_SOURCE_DIR}/Lib")
set_default_target_setting(shadervst-controls)
