add_library(slipstream_transport tcp.cc)
add_library(Slipstream::transport ALIAS slipstream_transport)
target_include_directories(slipstream_transport PUBLIC "${PROJECT_SOURCE_DIR}/include")
