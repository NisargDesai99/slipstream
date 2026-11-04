add_library(slipstream_session
        market_data_session.cc
        order_entry_session.cc
        ${PROJECT_SOURCE_DIR}/include/session/market_data_session.h
        ${PROJECT_SOURCE_DIR}/include/session/order_entry_session.h
)

add_library(Slipstream::session ALIAS slipstream_session)

target_include_directories(slipstream_session
        PUBLIC
        "${PROJECT_SOURCE_DIR}/include"
)

target_link_libraries(slipstream_session
        PUBLIC
        Slipstream::replay
)
