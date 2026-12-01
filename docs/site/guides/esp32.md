# ESP32

The repository is an ESP-IDF component. This page runs the smallest example on
a board, then shows how to add the component to your own project and what a
project has to configure.

**Builds with:** ESP-IDF 5.1, 5.3, 5.5 and 6.0, for the `esp32`, `esp32s2`,
`esp32s3`, `esp32c3` and `esp32c6` targets. It has run on an ESP32-S2, and
every on-board result is from that chip. The ESP32, S3, C3 and C6, and the
Arduino Nano ESP32 (an S3 board), have not run on hardware yet; tests on
those boards are coming next.

## Switch an LED from your PC

`examples/esp32_led` is a board that serves three tools: `set_led`,
`toggle_led` and `get_led`.

**Wiring.** GPIO → 330 Ω resistor → LED long leg; LED short leg → GND. The
example uses GPIO 2 unless you change it. An addressable RGB LED (WS2812)
will not work, since it needs a data protocol, not a level.

**Build and flash.**

```sh
cd examples/esp32_led
idf.py set-target esp32s2          # or esp32
idf.py menuconfig                  # "mqtt-mcp-cpp esp32_led example"
idf.py build flash monitor
```

In menuconfig set the WiFi name and password, the broker address (for example
`mqtt://192.168.1.10:1883`, the PC running the broker) and the LED's GPIO.

**Call it** from a PC on the same broker:

```sh
export MCP_EXAMPLE_BROKER_HOST=192.168.1.10
./build/examples/tool_client esp32-led set_led '{"on":true}'
./build/examples/tool_client esp32-led toggle_led
./build/examples/tool_client esp32-led get_led
```

Each reply is the LED's state, `on` or `off`.

```{mermaid} What happens when you run set_led.
sequenceDiagram
    participant PC as tool_client (PC)
    participant B as Broker
    participant T as esp-mqtt task (ESP32)
    participant H as set_led handler
    PC->>B: tools/call set_led {"on": true}
    B->>T: request over WiFi
    T->>H: validate arguments against the schema, then call
    H->>H: gpio_set_level()
    H-->>T: "on"
    T->>B: reply
    B->>PC: set_led replied: on
```

## The example's code

```{literalinclude} ../examples/esp32_led/main/main.cpp
:language: cpp
:start-at: // Kept out of app_main
:end-before: }  // namespace
```

```{literalinclude} ../examples/esp32_led/main/main.cpp
:language: cpp
:start-at: extern "C" void app_main()
```

The order matters: the node is created and its tools added, then `start()`,
and only then `esp_mqtt_client_start()`. After that the node belongs to the
esp-mqtt task, which runs the tool handlers.

## Add the component to your project

In your project's `main/idf_component.yml`:

```yaml
dependencies:
  mqtt-mcp-cpp:
    git: https://github.com/DanielDafnis/mqtt-mcp-cpp.git
```

and in `main/CMakeLists.txt`:

```cmake
idf_component_register(SRCS "main.cpp" INCLUDE_DIRS "."
                       REQUIRES mqtt-mcp-cpp mqtt esp_wifi esp_netif esp_event nvs_flash)
```

The component manager fetches ArduinoJson, the only dependency. The component
is not yet in the ESP Component Registry.

The component always builds the embedded profile with ArduinoJson, without
exceptions or RTTI. Its limits are under **mqtt-mcp-cpp** in
`idf.py menuconfig`; [Limits](../reference/limits.md) lists them with the
ESP-IDF defaults, which are sized for a small tool device.

## What your project must configure

| Setting | Value | Why |
| --- | --- | --- |
| MQTT 5 in esp-mqtt (`CONFIG_MQTT_PROTOCOL_5`) | on | The component turns it on for you (`MCP_ESP_MQTT5`). Without it a device cannot see where to reply. |
| `session.protocol_ver` in `esp_mqtt_client_config_t` | `MQTT_PROTOCOL_V_5` | Your code chooses the protocol at connect time. |
| `task.stack_size` in `esp_mqtt_client_config_t` | 16384 | Requests are parsed and tools run on the esp-mqtt task. The request path needs about 12.5 KB. |
| `CONFIG_ESP_MAIN_TASK_STACK_SIZE` | 14336 | `app_main` builds the tools and their schemas. Startup peaks near 12 KB; the default 3.5 KB overflows. |
| Last Will in `esp_mqtt_client_config_t` | `mcp::node::presence_offline(id)` | So the broker marks the device offline if it loses power. |
| `CONFIG_MQTT_USE_CUSTOM_CONFIG=y`, `CONFIG_MQTT_EVENT_QUEUE_SIZE=2` | only with `MessageTask` | See below. |

On a chip without external RAM, the examples also keep WiFi and lwIP code in
flash instead of IRAM (`CONFIG_ESP_WIFI_IRAM_OPT=n` and the related options in
their `sdkconfig.defaults`). On the ESP32-S2 that freed about 22 KB of heap
with no change in latency.

The large objects (`McpNode` is about 37 KB) are created once on the heap at
startup, not on `app_main`'s stack and not as static data.

## A device that also calls other devices

Tool handlers run on the esp-mqtt task. A node has no locks, so anything else
that uses the node has to run on that task too.
`mcp::port::esp_idf::MessageTask` does this:

```cpp
#include "mcp/port/esp_idf_message_task.hpp"

auto* message_task = new mcp::port::esp_idf::MessageTask(client);

// From app_main or any other task: run this on the esp-mqtt task.
if (!message_task->post([node] { call_peer(*node); })) {
    // The table of waiting jobs is full (MCP_MAX_POSTED_JOBS); try again later.
}

// The run loop: run_tick() calls node.tick() on the esp-mqtt task and says how long to wait.
const auto wait = message_task->run_tick(*node).value_or(std::chrono::milliseconds(200));
```

It needs two esp-mqtt settings in `sdkconfig.defaults`, and refuses to build
without them:

```text
CONFIG_MQTT_USE_CUSTOM_CONFIG=y
CONFIG_MQTT_EVENT_QUEUE_SIZE=2
```

With esp-mqtt's default queue of one event, a posted job would leave no room
for esp-mqtt's own event and its task would freeze. Setting
`CONFIG_MQTT_POLL_READ_TIMEOUT_MS=100` as well makes a posted job start within
100 ms instead of up to a second.

`examples/esp32_tool_server` shows the whole pattern: set
`MCP_EXAMPLE_PEER_DEVICE` to `echo-server` in menuconfig and the board calls
the PC's `echo` tool every few seconds while still serving its own.

## Broker settings that matter

Mosquitto leaves Nagle's algorithm on by default, which adds about 190 ms to
every request to a microcontroller. Put `set_tcp_nodelay true` in
`mosquitto.conf`. [Brokers and security](broker.md) has the details and
[the measurements](../reference/measurements.md) show the difference.
