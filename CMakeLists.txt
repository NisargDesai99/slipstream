cmake_minimum_required(VERSION 3.25)

project(slipstream LANGUAGES CXX)
add_compile_options(
        -Wall
        -Wextra
        -Wpedantic
)

include(CTest)
include(FetchContent)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

set(BUILD_PYTHON OFF CACHE BOOL "" FORCE)
set(CSV_BUILD_PROGRAMS OFF CACHE BOOL "" FORCE)
set(CSV_BUILD_TESTS OFF CACHE BOOL "" FORCE)

# Appropriate for the current small replay input.
set(CSV_ENABLE_THREADS OFF CACHE BOOL "" FORCE)

FetchContent_Declare(
        csv_parser
        GIT_REPOSITORY https://github.com/vincentlaucsb/csv-parser.git
        # Immutable commit underlying release 5.3.0.
        GIT_TAG 32e99be14236b0585f33fb96f37e4fefc363f448
)

FetchContent_MakeAvailable(csv_parser)

FetchContent_Declare(
        cxxopts
        GIT_REPOSITORY https://github.com/jarro2783/cxxopts.git
        GIT_TAG v3.3.1
)

FetchContent_MakeAvailable(cxxopts)

add_subdirectory(src)
add_subdirectory(apps)

if (BUILD_TESTING)
    add_subdirectory(tests)
endif ()
