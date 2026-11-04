add_library(slipstream_analytics
        vwap.cc
        ${PROJECT_SOURCE_DIR}/include/slipstream/analytics/vwap.h
)

add_library(Slipstream::analytics ALIAS slipstream_analytics)

target_include_directories(slipstream_analytics
        PUBLIC
        "${PROJECT_SOURCE_DIR}/include"
)
