cmake_minimum_required(VERSION 3.16)
project(wayland_gl_snake LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(PkgConfig REQUIRED)
pkg_check_modules(SDL2 REQUIRED sdl2)
find_package(OpenGL REQUIRED)

add_executable(snake_wayland_gl
    src/main.cpp
    src/gl_loader.cpp
    src/renderer.cpp
    src/game.cpp
)

target_include_directories(snake_wayland_gl PRIVATE
    src
    ${SDL2_INCLUDE_DIRS}
)

target_compile_options(snake_wayland_gl PRIVATE
    -Wall
    -Wextra
    -Wpedantic
)

target_link_libraries(snake_wayland_gl PRIVATE
    ${SDL2_LIBRARIES}
    OpenGL::GL
    m
)