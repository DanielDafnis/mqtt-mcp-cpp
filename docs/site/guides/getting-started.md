# Getting started on Linux

This page builds the library, starts a device that serves one tool, and calls
it from a second program. It needs a C++17 compiler, CMake 3.16 or newer, and
an MQTT 5 broker.

## 1. A broker

Any MQTT 5 broker works. With Mosquitto 2:

```sh
sudo apt install mosquitto        # listens on localhost:1883
```

or, without installing anything:

```sh
docker run --rm -p 1883:1883 eclipse-mosquitto:2 mosquitto -c /mosquitto-no-auth.conf
```

## 2. Build

```sh
git clone https://github.com/DanielDafnis/mqtt-mcp-cpp.git
cd mqtt-mcp-cpp
cmake -B build -DCMAKE_BUILD_TYPE=Debug -DMCP_BUILD_EXAMPLES=ON
cmake --build build -j
ctest --test-dir build --output-on-failure
```

The Linux MQTT port uses Eclipse Paho. If Paho MQTT C++ is not installed,
CMake downloads and builds it, so the first configure needs network access.
[Build options](../reference/options.md) lists the alternatives.

## 3. Serve a tool

```sh
./build/examples/echo_server
```

```text
echo-server listening as "echo-server" (tcp://localhost:1883). Ctrl+C to stop.
```

`echo_server` is a device with the id `echo-server` and one tool, `echo`,
which returns its `text` argument.

## 4. Call it

In a second terminal:

```sh
./build/examples/tool_client
```

```text
capabilities (retained, no request sent): {"capabilities":{"tools":{"listChanged":true}}, ...}
tools (retained, no request sent): {"tools":[{"name":"echo", ...}], ...}
echo replied: hello from tool_client
```

The first two lines came from the broker's retained messages: the client
learned what the device offers without asking it. The third is the reply to a
`tools/call` request.

`tool_client` can call any tool on any device:

```sh
./build/examples/tool_client <device> <tool> '<json arguments>'
./build/examples/tool_client echo-server echo '{"text":"hi"}'
```

Both examples read the broker address from `MCP_EXAMPLE_BROKER_HOST` and
`MCP_EXAMPLE_BROKER_PORT`.

## 5. The server, line by line

This is the whole of `examples/echo_server/main.cpp`. The numbered comments
are the steps every device follows: connect, wrap the client, create the node,
add tools, start, and run the loop.

```{literalinclude} ../examples/echo_server/main.cpp
:language: cpp
:start-at: int main()
```

## 6. Use it in your own project

With CMake's FetchContent:

```cmake
include(FetchContent)
FetchContent_Declare(mqtt-mcp-cpp
    GIT_REPOSITORY https://github.com/DanielDafnis/mqtt-mcp-cpp.git
    GIT_TAG main)
FetchContent_MakeAvailable(mqtt-mcp-cpp)
target_link_libraries(your_app PRIVATE mcp::core mcp::port::paho)
```

Or install it and use `find_package`:

```sh
cmake -B build -DCMAKE_BUILD_TYPE=Release -DMCP_BUILD_TESTS=OFF
cmake --build build -j && cmake --install build --prefix /your/prefix
```

```cmake
find_package(mqtt-mcp-cpp 0.1 REQUIRED)
target_link_libraries(your_app PRIVATE mcp::core mcp::port::paho)
```

Other build systems can use pkg-config for the core:
`pkg-config --cflags --libs mqtt-mcp-cpp`.

The library is static. Its profile, features and limits travel with it, so
your code always sees the same type layouts the library was built with.

## Next

- [Serving tools](serving-tools.md) and [Calling tools](calling-tools.md)
- [ESP32](esp32.md), to put the serving side on a board
