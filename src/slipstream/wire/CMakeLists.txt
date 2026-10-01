add_library(slipstream_wire
        encoder.cc
        decoder.cc
)

add_library(
        Slipstream::wire ALIAS slipstream_wire)

target_include_directories(slipstream_wire
        PUBLIC
        "${PROJECT_SOURCE_DIR}/include"
)


