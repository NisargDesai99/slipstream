add_library(slipstream_codec
        encoder.cc
        decoder.cc
)

add_library(
        Slipstream::codec ALIAS slipstream_codec)

target_include_directories(slipstream_codec
        PUBLIC
        "${PROJECT_SOURCE_DIR}/include"
)


