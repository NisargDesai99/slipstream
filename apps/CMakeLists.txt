add_executable(slipstream
        slipstream_main.cc
        ../include/utils/spsc.h
)

add_executable(market_data_client
        market_data_client_main.cc
        ../include/transport/transport_old.h
)

add_executable(order_entry_client
        order_entry_client_main.cc
)

target_link_libraries(slipstream
        PRIVATE Slipstream::codec
        Slipstream::analytics
        Slipstream::matching_engine
        cxxopts::cxxopts
)

target_link_libraries(market_data_client
        PRIVATE
        Slipstream::codec
        Slipstream::session
        cxxopts::cxxopts
)

target_link_libraries(order_entry_client
        PRIVATE
        Slipstream::codec
        Slipstream::session
        cxxopts::cxxopts
)
