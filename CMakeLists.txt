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

# Unit tests cover the pure simulation math (noise, field, particle);
# none of it needs a compositor, so the test binary does not link Mir.
enable_testing()
pkg_check_modules(GTEST gtest_main IMPORTED_TARGET)
if(GTEST_FOUND)
    add_executable(derive_tests
        tests/noise_test.cpp
        tests/flow_field_test.cpp
        tests/particle_test.cpp
        tests/vortex_test.cpp
        src/noise.cpp
        src/flow_field.cpp
    )
    target_include_directories(derive_tests PRIVATE src)
    target_link_libraries(derive_tests PkgConfig::GTEST)
    add_test(NAME derive_tests COMMAND derive_tests)
endif()
