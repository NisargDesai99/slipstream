add_library(slipstream_replay
  csv_reader.cc
)

add_library(Slipstream::replay ALIAS slipstream_replay)

target_include_directories(slipstream_replay
  PUBLIC
  "${PROJECT_SOURCE_DIR}/include"
)
