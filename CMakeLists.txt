cmake_minimum_required(VERSION 3.25)

project(slipstream LANGUAGES CXX)
add_compile_options(
        -Wall
        -Wextra
        -Wpedantic
)

include(CTest)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

add_subdirectory(src)
add_subdirectory(apps)

if (BUILD_TESTING)
    add_subdirectory(tests)
endif ()
