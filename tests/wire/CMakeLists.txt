add_executable(slipstream_codec_tests
        encoder_test.cc
        decoder_test.cc
        sync_test.cc
)

target_link_libraries(slipstream_codec_tests
        PRIVATE
        Slipstream::codec
        Slipstream::session
        GTest::gtest_main
)

include(GoogleTest)
gtest_discover_tests(slipstream_codec_tests)
