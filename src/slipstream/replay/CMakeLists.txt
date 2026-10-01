add_library(slipstream_replay
        csv_wrapper.cc
)

add_library(Slipstream::replay ALIAS slipstream_replay)

target_link_libraries(slipstream_replay
        PRIVATE
        Slipstream::wire
        PUBLIC
        csv
)

target_include_directories(slipstream_replay
        PUBLIC
        "${PROJECT_SOURCE_DIR}/include"
)
