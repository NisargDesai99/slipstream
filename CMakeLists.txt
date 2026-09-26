cmake_minimum_required(VERSION 4.3)

include(FetchContent)

project(slipstream)
project(market_data_client)
project(order_entry_client)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

add_executable(slipstream
        slipstream.cc
)

add_executable(market_data_client
        wire/market_data.h
        wire/shared.h
        wire/encoder.h
        market_data_client.cc
)

add_executable(order_entry_client
        order_entry_client.cc
)