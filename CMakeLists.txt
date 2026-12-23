cmake_minimum_required(VERSION 3.27)

project(burn-my-windows
    DESCRIPTION "Burn My Windows effects for Hyprland"
    VERSION 0.1
    LANGUAGES CXX
)

set(CMAKE_CXX_STANDARD 23)

# common.glsl and the shaders of Burn My Windows, and the ones from shaders/
set(SHADER_DIR "" CACHE PATH "Directory with the shaders")
if(NOT SHADER_DIR)
    message(FATAL_ERROR "SHADER_DIR is not set")
endif()

add_library(burn-my-windows SHARED src/main.cpp src/Effect.cpp src/LastContent.cpp)
target_compile_definitions(burn-my-windows PRIVATE SHADER_DIR="${SHADER_DIR}")
target_compile_options(burn-my-windows PRIVATE -Wall -Wextra -Wno-unused-parameter)
if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    # Otherwise, the plugin stays in memory after it was unloaded
    target_compile_options(burn-my-windows PRIVATE -fno-gnu-unique)
endif()

find_package(PkgConfig REQUIRED)
pkg_check_modules(deps REQUIRED IMPORTED_TARGET
    hyprland libdrm libinput libudev pangocairo pixman-1 wayland-server xkbcommon glesv2 egl
)
target_link_libraries(burn-my-windows PRIVATE rt PkgConfig::deps)

install(TARGETS burn-my-windows)
