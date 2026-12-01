# SPDX-License-Identifier: Apache-2.0
# A consumer of the installed package, built by tests/check_package.cmake: find_package() plus both targets.
cmake_minimum_required(VERSION 3.16)
project(mqtt_mcp_cpp_consumer LANGUAGES CXX)

find_package(mqtt-mcp-cpp REQUIRED)

add_executable(consumer main.cpp)
target_link_libraries(consumer PRIVATE mcp::core)
if(TARGET mcp::port::paho)
    target_link_libraries(consumer PRIVATE mcp::port::paho)
    target_compile_definitions(consumer PRIVATE CONSUMER_HAS_PAHO)
endif()
