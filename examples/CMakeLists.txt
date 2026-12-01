# SPDX-License-Identifier: Apache-2.0
add_executable(echo_server echo_server/main.cpp)
target_link_libraries(echo_server PRIVATE mcp::core mcp::port::paho)

add_executable(tool_client tool_client/main.cpp)
target_link_libraries(tool_client PRIVATE mcp::core mcp::port::paho)

add_executable(mesh_janitor mesh_janitor/main.cpp)
target_link_libraries(mesh_janitor PRIVATE mcp::core mcp::port::paho)
