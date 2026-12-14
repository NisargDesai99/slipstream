include(FetchContent)

FetchContent_Declare(
        googletest
        GIT_REPOSITORY https://github.com/google/googletest.git
        GIT_TAG v1.18.0
)

FetchContent_MakeAvailable(googletest)

add_subdirectory(wire)

add_executable(slipstream_matching_tests matching_engine_test.cc execution_test.cc)
target_link_libraries(slipstream_matching_tests
        PRIVATE
        Slipstream::matching_engine
        GTest::gtest_main
)

include(GoogleTest)
gtest_discover_tests(slipstream_matching_tests)

add_executable(slipstream_int128_tests int128_test.cc)
target_include_directories(slipstream_int128_tests PRIVATE ${PROJECT_SOURCE_DIR}/include)
target_link_libraries(slipstream_int128_tests PRIVATE GTest::gtest_main)
gtest_discover_tests(slipstream_int128_tests)

add_executable(slipstream_server_tests server_processing_test.cc)
target_link_libraries(slipstream_server_tests
        PRIVATE Slipstream::session GTest::gtest_main)
target_compile_definitions(slipstream_server_tests
        PRIVATE SLIPSTREAM_SERVER_PATH="$<TARGET_FILE:slipstream>")
add_dependencies(slipstream_server_tests slipstream market_data_client order_entry_client)
gtest_discover_tests(slipstream_server_tests PROPERTIES TIMEOUT 30)

add_executable(slipstream_feed_transport_tests tcp_feed_transport_test.cc)
target_link_libraries(slipstream_feed_transport_tests
        PRIVATE Slipstream::session GTest::gtest_main)
gtest_discover_tests(slipstream_feed_transport_tests PROPERTIES TIMEOUT 10)
