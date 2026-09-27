cmake_minimum_required(VERSION 4.3)

include(FetchContent)

# Declare google test targets
FetchContent_Declare(
        googletest
        GIT_REPOSITORY https://github.com/google/googletest.git
        GIT_TAG v1.18.0
)

# Make googletest targets available to this project
FetchContent_MakeAvailable(googletest)

project(slipstream)
project(market_data_client)
project(order_entry_client)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

add_executable(slipstream
        slipstream.cc
)

add_executable(market_data_client
        wire/market_data.h
        wire/shared.h
        wire/encoder.h
        market_data_client.cc
)

add_executable(order_entry_client
        order_entry_client.cc
)

# 1. Define your main application or library logic
add_library(wire wire/encoder.cc wire/encoder.h)
target_include_directories(wire PUBLIC src)

# 2. Enable testing capabilities and dive into the tests folder
enable_testing() #
add_subdirectory(tests) #

# 3. Create your test executable
add_executable(encoder_test encoder_test.cc) #

# 4. Link GoogleTest (gtest_main automatically provides a main() function)
# Also link the code library ('my_math') you intend to test.
target_link_libraries(encoder_Test
        PRIVATE
        gtest_main
        my_math    # Your actual code target
)

include(GoogleTest)
gtest_discover_tests(unit_tests)