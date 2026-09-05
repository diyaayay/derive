cmake_minimum_required(VERSION 3.16)
project(derive CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

include(FindPkgConfig)
pkg_check_modules(MIRAL miral REQUIRED IMPORTED_TARGET)

add_executable(derive
    src/main.cpp
    src/drift_window_manager.cpp
    src/noise.cpp
    src/flow_field.cpp
)
target_link_libraries(derive PkgConfig::MIRAL)
