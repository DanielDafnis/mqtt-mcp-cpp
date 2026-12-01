# mqtt-mcp-cpp

**The [Model Context Protocol](https://modelcontextprotocol.io/) over MQTT 5,
in C++17.** One library, from a Linux machine down to a microcontroller with
a few tens of kilobytes of RAM, so the devices on one broker can offer tools
to each other and call them.

[![CI](https://github.com/DanielDafnis/mqtt-mcp-cpp/actions/workflows/ci.yml/badge.svg)](https://github.com/DanielDafnis/mqtt-mcp-cpp/actions/workflows/ci.yml)
[![License: Apache-2.0](https://img.shields.io/github/license/DanielDafnis/mqtt-mcp-cpp?color=blue)](LICENSE)
[![C++17](https://img.shields.io/badge/C%2B%2B-17-00599C?logo=cplusplus&logoColor=white)](CMakeLists.txt)
[![MQTT 5.0](https://img.shields.io/badge/MQTT-5.0-660066)](https://docs.oasis-open.org/mqtt/mqtt/v5.0/mqtt-v5.0.html)
[![MCP 2026-07-28](https://img.shields.io/badge/MCP-2026--07--28-1f6feb)](https://modelcontextprotocol.io/specification/2026-07-28)
[![Status: pre-release](https://img.shields.io/badge/status-pre--release-orange)](#status)

<p align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="docs/assets/mesh-dark.svg">
    <img src="docs/assets/mesh-light.svg" width="880"
         alt="A Linux PC, a Raspberry Pi, an ESP32 and another microcontroller each connect only to an MQTT 5 broker. The PC calls the ESP32's set_led tool through the broker.">
  </picture>
</p>

## Why

MCP lets one program offer **tools** to another: named functions with a
description and typed arguments. It is normally carried over stdio or HTTP,
and both assume the caller can reach the server directly.

A lot of hardware cannot be reached that way: a sensor behind a home router,
a board that sleeps most of the day, a machine on a factory network. What
those devices usually do have is an outbound connection to an MQTT broker.
This library carries MCP over that broker, so devices never connect to each
other and none of them needs an open port, a fixed address or an HTTP
server.

- **Small enough for a microcontroller.** MCP 2026-07-28 is stateless, so a
  device keeps nothing per caller. In the embedded profile every container
  has a fixed capacity and a request allocates nothing from the heap.
- **No exceptions, no RTTI** in the core.
- **Discovery without asking.** Each device leaves retained messages on the
  broker that say whether it is online and which tools it has.
- **A written specification.** The [MQTT binding](docs/architecture/mqtt-binding.md)
  defines the topics and rules, with a conformance suite, so another
  implementation can interoperate.
- **Written from the specs.** No other MCP implementation is a dependency.

## In code

A device that serves a tool:

```cpp
#include "mcp/mcp.hpp"
#include "mcp/port/paho.hpp"   // or "mcp/port/esp_idf.hpp" on an ESP32

mcp::McpNode node("led-board", mcp::CorrelationMode::Mqtt5Properties, transport, clock, server_info);

// Anything that can be refused returns a result the compiler makes you read.
const mcp::AddToolResult added =
    node.add_tool("set_led", "Turns the LED on or off.",
                  mcp::schema().required("on", mcp::boolean("true = on, false = off")),
                  [](const mcp::ToolArgs& args) {
                      set_led(args.get_bool("on"));
                      return "done";
                  });
if (!added) {
    std::cerr << "set_led was refused: " << to_string(added.error()) << "\n";
}
if (!node.start()) {
    std::cerr << "a tool, resource or prompt list is too large to publish\n";
}
```

Another device calling it. The callback runs exactly once: with the reply,
an error from the device, or a timeout.

```cpp
const bool sent = other_node.call_tool("led-board", "set_led", mcp::args().set("on", true),
                                       std::chrono::seconds(3), [](const mcp::ToolCallResult& result) {
                                           std::cout << (result.ok() ? result.text() : result.error_message())
                                                     << "\n";
                                       });
```

## How a call travels

Every device has an id and a few topics under `mcp/<device>/`. A call is two
MQTT messages:

```mermaid
sequenceDiagram
    participant PC as PC (tool-client)
    participant B as Broker
    participant ESP as ESP32 (esp32-led)
    PC->>B: PUBLISH mcp/esp32-led/rpc/request<br/>tools/call set_led {"on": true}<br/>reply to mcp/tool-client/rpc/response
    B->>ESP: the request
    Note over ESP: checks the arguments,<br/>runs the handler
    ESP->>B: PUBLISH mcp/tool-client/rpc/response<br/>result "on"
    B->>PC: the reply
```

| Topic | Retained | Carries |
| --- | --- | --- |
| `mcp/<device>/rpc/request` | no | requests sent to the device |
| `mcp/<device>/rpc/response` | no | replies to requests the device sent |
| `mcp/<device>/presence` | yes | whether the device is online |
| `mcp/<device>/capability` | yes | what the device supports |
| `mcp/<device>/tools`, `/resources`, `/prompts` | yes | its tool, resource and prompt lists |

Requests and replies use QoS 1. A device remembers its recent replies, so a
request that the broker delivers twice runs once. With an MQTT 3.1.1 broker
the reply address goes into the topic instead of MQTT 5 properties
(`CorrelationMode::TopicPair`).

## Measured on an ESP32-S2

`examples/esp32_tool_server` over WiFi, Mosquitto on the same LAN, on a
board with no external RAM:

| | |
| --- | --- |
| **18-hour run** | 254,102 requests from 50 callers, no wrong reply, no leak, no heap fragmentation |
| **Broker restarts** | 17 of 17 recovered without help |
| **Latency** | median 64 ms per tool call, about 12 calls per second ([with Nagle off on the broker](#broker)) |
| **Flash** | about 68 KB for the library, of an 878 KB image |
| **Static RAM** | about 21 KB, mostly the fixed JSON pools |
| **Heap per request** | none |
| **Headroom** | about 27 KB of heap left for your handlers at the worst moment seen |
| **Serving and calling** | the same board serves tools and calls a peer's tool at once |

## Architecture

<p align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="docs/assets/architecture-dark.svg">
    <img src="docs/assets/architecture-light.svg" width="880"
         alt="Your application sits on the core: McpNode, the MCP and JSON-RPC layer, and the MQTT logic. The core reaches a JSON library through json::Value and an MQTT client through a port that implements ITransport.">
  </picture>
</p>

- **Core** (`include/mcp/`, `src/`): parses and validates MCP messages,
  dispatches them, matches replies to requests and builds every topic. It
  has no threads, no sockets and no clock of its own.
- **Port** (`src/port/<name>/`): adapts one MQTT client to the four
  functions of `ITransport`, in about 150 lines. Connecting, TLS and
  credentials stay with your application.
- **JSON** is a build-time choice behind `json::Value`. No public header
  names a JSON library.
- **Two profiles.** The default uses the standard containers.
  `MCP_PROFILE_EMBEDDED` swaps each for a fixed-capacity one; anything that
  does not fit is refused and reported, never truncated.

| Target | Port | Status |
| --- | --- | --- |
| Linux, SBC | `PahoTransport` (Eclipse Paho MQTT C++) | Full test suite, plus tests against a real Mosquitto |
| ESP32 | `EspMqttTransport` (ESP-IDF 5.1 to 6.0) | Runs on an ESP32-S2; built in CI for `esp32`, `esp32s2`, `esp32s3`, `esp32c3` and `esp32c6` |
| Other microcontrollers | your own `ITransport` | The core cross-compiles for `arm-none-eabi` in CI |

**Hardware tested so far: the ESP32-S2 only.** The ESP32, ESP32-S3,
ESP32-C3 and ESP32-C6 build in CI but have not run on a board. The
Raspberry Pi Pico W and the Arduino Nano ESP32 have not been tested on
hardware either. Board tests for all of them are coming next; see
[Status](#status).

## Getting started

You need a C++17 compiler, CMake 3.16 or newer and an MQTT 5 broker, for
example `sudo apt install mosquitto`.

```sh
cmake -B build -DCMAKE_BUILD_TYPE=Debug -DMCP_BUILD_EXAMPLES=ON
cmake --build build -j
ctest --test-dir build --output-on-failure

./build/examples/echo_server &                               # a device with one tool, "echo"
./build/examples/tool_client                                 # reads its tool list, then calls it
./build/examples/tool_client echo-server echo '{"text":"hi"}'   # any device, tool and arguments
```

If Paho MQTT C++ is not installed, CMake downloads and builds it, so the
first configure needs network access.

### On an ESP32

`examples/esp32_led` is the shortest end-to-end project: a board that
switches an LED on a GPIO.

```sh
cd examples/esp32_led
idf.py set-target esp32s2 && idf.py menuconfig    # WiFi, broker address, LED GPIO
idf.py build flash monitor
```

```sh
MCP_EXAMPLE_BROKER_HOST=<broker> ./build/examples/tool_client esp32-led set_led '{"on":true}'
```

### Examples

| Example | Runs on | Shows |
| --- | --- | --- |
| [`echo_server`](examples/echo_server/main.cpp) | Linux | Serving a tool, the run loop |
| [`tool_client`](examples/tool_client/main.cpp) | Linux | Reading a device's retained documents, calling any tool |
| [`mesh_janitor`](examples/mesh_janitor/main.cpp) | Linux, beside the broker | Clearing the documents of devices that are gone |
| [`esp32_led`](examples/esp32_led/main/main.cpp) | ESP32 | The smallest device: three LED tools |
| [`esp32_tool_server`](examples/esp32_tool_server/main/main.cpp) | ESP32 | Serving and calling a peer at once, with heap and stack logging |
| [`esp32_ram_probe`](examples/esp32_ram_probe/main/main.cpp) | ESP32 | Memory measurements with no network |

## Use it in your project

**CMake, with FetchContent:**

```cmake
include(FetchContent)
FetchContent_Declare(mqtt-mcp-cpp
    GIT_REPOSITORY https://github.com/DanielDafnis/mqtt-mcp-cpp.git
    GIT_TAG main)
FetchContent_MakeAvailable(mqtt-mcp-cpp)
target_link_libraries(your_app PRIVATE mcp::core mcp::port::paho)
```

**CMake, installed:**

```sh
cmake -B build -DCMAKE_BUILD_TYPE=Release -DMCP_BUILD_TESTS=OFF
cmake --build build -j && cmake --install build --prefix /your/prefix
```

```cmake
find_package(mqtt-mcp-cpp 0.1 REQUIRED)
target_link_libraries(your_app PRIVATE mcp::core mcp::port::paho)
```

**Other build systems:** `pkg-config --cflags --libs mqtt-mcp-cpp` for the
core.

**ESP-IDF:** add the component to your project's `main/idf_component.yml`
and to `REQUIRES mqtt-mcp-cpp mqtt` in `main/CMakeLists.txt`:

```yaml
dependencies:
  mqtt-mcp-cpp:
    git: https://github.com/DanielDafnis/mqtt-mcp-cpp.git
```

The component builds the embedded profile with ArduinoJson, turns on MQTT 5
in esp-mqtt, and puts its limits under **mqtt-mcp-cpp** in
`idf.py menuconfig`. Your project still has to give the tasks enough stack:
16 KB for the esp-mqtt task (`task.stack_size`), where requests are handled,
and about 14 KB for the main task while it registers tools
(`CONFIG_ESP_MAIN_TASK_STACK_SIZE`).

The library is static. Its profile, features and limits travel with it, so
your code always sees the same type layouts the library was built with.

<details>
<summary><b>Build options</b></summary>

| Option | Default | Effect |
| --- | --- | --- |
| `MCP_PROFILE_EMBEDDED` | `OFF` | Fixed-capacity containers, no exceptions, no RTTI |
| `MCP_JSON_BACKEND` | `nlohmann` | `arduinojson` for the embedded backend |
| `MCP_ENABLE_RESOURCES`, `MCP_ENABLE_PROMPTS` | `ON` | Turn off for a tools-only device |
| `MCP_CONFIG_DEFINITIONS` | empty | Limits from `include/mcp/config.hpp`, e.g. `MCP_MAX_PAYLOAD_BYTES=4096;MCP_MAX_TOOLS=8`. Set limits here, not with `-D` flags: these are exported to everything that links the library |
| `MCP_BUILD_PORT_PAHO` | `ON` on a host | Build the Paho port; turn off when you write your own |
| `MCP_PAHO` | `AUTO` | `AUTO` uses an installed Paho or downloads one, `SYSTEM` requires an installed one, `BUNDLED` always downloads |
| `MCP_BUILD_EXAMPLES` | `OFF` | Build the Linux examples |
| `MCP_BUILD_INTEGRATION_TESTS` | `OFF` | Tests against the broker in `MCP_TEST_BROKER` (default `tcp://localhost:1883`) |
| `MCP_BUILD_FUZZERS` | `OFF` | libFuzzer targets (Clang); `ctest -L fuzz` replays their seed corpora |
| `MCP_ENABLE_SANITIZERS`, `MCP_WARNINGS_AS_ERRORS` | `OFF` | ASan and UBSan; `-Werror` for the library |

</details>

## One thread per node

A node has no locks. Register tools before the MQTT client starts; after
that, use the node from one thread only. Each port has a helper for it:

- **Paho:** `mcp::port::paho::Inbox` queues Paho's messages and connection
  changes, and your run loop hands them to the node.

  ```cpp
  mcp::port::paho::Inbox inbox(connection_manager);
  client.set_connected_handler([&](const std::string&) { inbox.on_connected(); });
  client.set_connection_lost_handler([&](const std::string&) { inbox.on_disconnected(); });
  node.start();
  connection_manager.set_message_handler(inbox.handler());
  connection_manager.on_connected();

  while (running) {
      inbox.wait(node.tick().value_or(std::chrono::milliseconds(200)));
      inbox.drain([&](const mcp::transport::MqttMessage& message) { node.route(message); });
  }
  ```

- **ESP32:** tool handlers already run on the esp-mqtt task. A device that
  only serves tools needs nothing more. One that also calls other devices
  uses `mcp::port::esp_idf::MessageTask` to run those calls and `tick()` on
  that task; it needs `CONFIG_MQTT_USE_CUSTOM_CONFIG=y` and
  `CONFIG_MQTT_EVENT_QUEUE_SIZE=2`, and refuses to build without them.

## Broker

Any MQTT 5 broker works. With Mosquitto:

- **`set_tcp_nodelay true`.** Mosquitto leaves Nagle's algorithm on, which
  adds about 190 ms to every request to a microcontroller. On the ESP32-S2
  the median went from 252 ms to 64 ms with this setting.
- **`max_packet_size`.** If you set one, tell the ESP32 port with
  `set_broker_maximum_packet_size()`, since esp-mqtt does not report the
  broker's limit. The Paho port reads it from the connection.
- **Retained documents.** A device's capability and tool documents have no
  expiry, so a device that is asleep still shows what it offers. To remove
  those of devices that are gone for good, run
  [`mesh_janitor`](examples/mesh_janitor/main.cpp) beside the broker: it
  clears a device's documents after it has been offline for a set time (one
  day by default), and those of every offline device when it is stopped
  cleanly. A broker without persistence, Mosquitto's default, also drops
  them all when it restarts; devices publish theirs again on reconnect.

[`tests/integration/mosquitto.conf`](tests/integration/mosquitto.conf) is a
working configuration for testing.

**Security comes from the broker.** The library adds no authentication of
its own: a device id is an address, not an identity. Outside a trusted
network, use TLS and give each device its own broker permissions. See
[SECURITY.md](SECURITY.md).

## Status

**Pre-release.** Tools, resources and prompts are implemented, and every
item of the binding that software can check has a conformance test. The API
may change between minor versions until 1.0.

Not there yet:

- **Most boards have not run the library yet.** Every on-board result
  so far comes from an ESP32-S2. These are next:

  | Board | Chip | Where it stands |
  | --- | --- | --- |
  | ESP32, ESP32-S3, ESP32-C3, ESP32-C6 dev boards | the same | Builds in CI; not run on a board |
  | Arduino Nano ESP32 | ESP32-S3 | Not tested on hardware |
  | Raspberry Pi Pico W | RP2040 | Not tested on hardware; it needs its own `ITransport` port |

- **Desktop MCP applications cannot connect directly.** They speak stdio or
  HTTP, not MQTT, so reaching these devices from one needs a bridge that
  does not exist yet. Today both ends of a call use this library or another
  implementation of the binding.
- **Out of scope:** OAuth, HTTP and SSE transports, tasks, pagination,
  progress and elicitation. Cancellation is specified in the binding and
  not implemented.

## Documentation

| | |
| --- | --- |
| [MQTT binding](docs/architecture/mqtt-binding.md) | The topics, correlation, discovery and delivery rules, with the conformance checklist |
| [Decision records](docs/adr/) | Why each design choice was made |
| [CONTRIBUTING.md](CONTRIBUTING.md) | Building, testing and the rules that matter, including AI-assisted contributions |
| [AGENTS.md](AGENTS.md) | The architecture and hard rules, for contributors and their tools |
| [SECURITY.md](SECURITY.md) | The trust model, and how to report a vulnerability |
| [docs/site/](docs/site/) | The source of the documentation site: guides, concepts, measurements and the API reference. `docs/site/build.sh` builds it |

Every public function is documented in its header. `mkdir -p build &&
doxygen` in the repository root builds the API reference into
`build/doxygen`.

## License

[Apache License 2.0](LICENSE). See [NOTICE](NOTICE) and
[THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
