# ADR-0002: Split the code into a portable core and thin ports behind `ITransport`

- **Status:** Accepted
- **Date:** 2026-11-04
- **Related:** `include/mcp/transport/transport.hpp`, `src/port/paho/`, `src/port/esp_idf/`

## Context

The same protocol logic must run on Linux machines and on microcontrollers.
Each platform has a different MQTT client (Paho on Linux, esp-mqtt on
ESP-IDF, lwIP or Zephyr clients elsewhere). MQTT clients deliver messages
through callbacks, often on their own thread or task, not through a stream
that can be read in a blocking loop.

## Decision

Everything outside `src/port/` is the core: pure C++ with no MQTT library,
no RTOS and no hardware dependency. A port implements one small interface,
`transport::ITransport`:

- `publish(const MqttPublish&) -> bool`. It must never throw; a port
  catches its library's exceptions and returns `false`.
- `subscribe(filter)` and `unsubscribe(filter)`.
- `set_message_handler(MessageHandler)`: one callback for every inbound
  `MqttMessage`, whichever subscription matched.

Connecting, reconnecting, TLS and the Last Will belong to the application
and the client library, not to the interface. Ports convert MQTT 5
properties (response topic, correlation data, message expiry, user
properties) to and from the portable `MqttMessage`/`MqttPublish` structs.
Only a port's own header (`src/port/<name>/include/mcp/port/<name>.hpp`)
may name its MQTT library.

Two ports exist: `PahoTransport` (Linux/SBC, with helpers for connect
options and the broker's CONNACK limits) and `EspMqttTransport` (ESP-IDF,
which reassembles fragmented inbound messages).

## Alternatives considered

- **A blocking `recv()` interface.** Every real MQTT client is
  callback-driven, so each port would need a queue and a thread.
- **Ports that own the connection lifecycle.** Each client library models
  connection, TLS and the Will differently; abstracting that would make
  every port large.

## Consequences

- A port is about 100-150 lines. A port that needs more points to a
  missing piece of the interface.
- Inbound messages arrive on the client's thread. The core is not
  thread-safe, so a node that also makes calls must queue messages onto
  its own thread (ADR-0009).
- The ESP-IDF port does not yet read inbound user properties or enforce
  the broker's maximum packet size, as the Paho port does.
