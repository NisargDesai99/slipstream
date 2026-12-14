find_package(Threads REQUIRED)

add_library(slipstream_session
        market_data_session.cc
        order_entry_session.cc
        framed_connection.cc
        replay_sync.cc
        tcp_feed_transport.cc
        ${PROJECT_SOURCE_DIR}/include/session/market_data_session.h
        ${PROJECT_SOURCE_DIR}/include/session/order_entry_session.h
        ${PROJECT_SOURCE_DIR}/include/session/sync_control.h
)

add_library(Slipstream::session ALIAS slipstream_session)

target_include_directories(slipstream_session
        PUBLIC
        "${PROJECT_SOURCE_DIR}/include"
)

target_link_libraries(slipstream_session
        PUBLIC
        Slipstream::replay
        Slipstream::codec
        Slipstream::transport
        Threads::Threads
)

add_library(slipstream_server_session slipstream_session.cc)
add_library(Slipstream::server_session ALIAS slipstream_server_session)
target_link_libraries(slipstream_server_session
        PUBLIC Slipstream::session Slipstream::matching_engine)
