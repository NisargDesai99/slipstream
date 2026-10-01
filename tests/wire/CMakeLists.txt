add_executable(slipstream_wire_tests
        encoder_test.cc
        decoder_test.cc
)

target_link_libraries(slipstream_wire_tests
        PRIVATE
        Slipstream::wire
        GTest::gtest_main
)

include(GoogleTest)
gtest_discover_tests(slipstream_wire_tests)
