cmake_minimum_required(VERSION 3.16)
# C as well as C++: the generated xdg-shell protocol glue is a C file.
project(derive C CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
add_compile_options(-Wall -Wextra)

include(FindPkgConfig)
pkg_check_modules(MIRAL miral REQUIRED IMPORTED_TARGET)
pkg_check_modules(WAYLAND wayland-client REQUIRED IMPORTED_TARGET)

# The wallpaper is an ordinary xdg-shell client, and xdg-shell glue is
# not shipped as a library: every client generates it from the protocol
# XML with wayland-scanner. Same dance every Wayland client does.
find_program(WAYLAND_SCANNER wayland-scanner REQUIRED)
pkg_get_variable(WAYLAND_PROTOCOLS_DIR wayland-protocols pkgdatadir)
set(XDG_SHELL_XML ${WAYLAND_PROTOCOLS_DIR}/stable/xdg-shell/xdg-shell.xml)
set(WLGEN ${CMAKE_CURRENT_BINARY_DIR}/wayland-gen)
file(MAKE_DIRECTORY ${WLGEN})
add_custom_command(
    OUTPUT ${WLGEN}/xdg-shell-client-protocol.h ${WLGEN}/xdg-shell-protocol.c
    COMMAND ${WAYLAND_SCANNER} client-header ${XDG_SHELL_XML} ${WLGEN}/xdg-shell-client-protocol.h
    COMMAND ${WAYLAND_SCANNER} private-code ${XDG_SHELL_XML} ${WLGEN}/xdg-shell-protocol.c
    DEPENDS ${XDG_SHELL_XML}
    COMMENT "Generating xdg-shell protocol glue"
)

add_executable(derive
    src/main.cpp
    src/drift_window_manager.cpp
    src/noise.cpp
    src/flow_field.cpp
    src/wallpaper.cpp
    ${WLGEN}/xdg-shell-protocol.c
    ${WLGEN}/xdg-shell-client-protocol.h
)
target_include_directories(derive PRIVATE ${WLGEN})
target_link_libraries(derive PkgConfig::MIRAL PkgConfig::WAYLAND)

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
