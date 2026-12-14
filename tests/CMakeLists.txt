include(FetchContent)

FetchContent_Declare(
        googletest
        GIT_REPOSITORY https://github.com/google/googletest.git
        GIT_TAG v1.18.0
)

FetchContent_MakeAvailable(googletest)

add_subdirectory(wire)

include(GoogleTest)

add_executable(slipstream_int128_tests int128_test.cc)
target_include_directories(slipstream_int128_tests PRIVATE ${PROJECT_SOURCE_DIR}/include)
target_link_libraries(slipstream_int128_tests PRIVATE GTest::gtest_main)
gtest_discover_tests(slipstream_int128_tests)
