add_subdirectory(analytics)
add_subdirectory(codec)
add_subdirectory(replay)

add_library(slipstream_matching_engine
        matching_engine.cc
        execution_engine.cc
        execution_thresholds.cc
        ${PROJECT_SOURCE_DIR}/include/slipstream/analytics/matching_engine.h
)

add_library(Slipstream::matching_engine ALIAS slipstream_matching_engine)
target_link_libraries(slipstream_matching_engine PUBLIC Slipstream::analytics)

target_include_directories(slipstream_matching_engine
        PUBLIC
        "${PROJECT_SOURCE_DIR}/include"
)
