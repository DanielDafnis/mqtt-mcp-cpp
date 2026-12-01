# ADR-0028: Have the application give the ESP-IDF port the broker's packet limit

- **Status:** Accepted
- **Date:** 2026-11-12
- **Related:** ADR-0002, `src/port/esp_idf/include/mcp/port/esp_idf.hpp`,
  `src/port/esp_idf/EspMqttTransport.cpp`, `src/port/paho/include/mcp/port/paho.hpp`

## Context

MQTT 5 lets a broker announce a Maximum Packet Size in CONNACK, and a client
must not send a larger packet (MQTT 5.0 §3.2.2.3.6). A broker that receives one
drops the connection. `PahoTransport` reads the limit from Paho's connect
response and refuses larger publishes. `EspMqttTransport` sent everything.

On an ESP32-S2 pointed at a Mosquitto with `max_packet_size 512`, the device
published its 700-byte retained tools document on every connect. The broker
dropped it, and esp-mqtt reconnected every 15 seconds without ever answering a
request.

esp-mqtt (checked in ESP-IDF v5.5.6) parses the CONNACK limit into a private
struct and does not check publishes against it. Neither its public API nor
the `MQTT_EVENT_CONNECTED` event exposes the value.

## Decision

- `EspMqttTransport::set_broker_maximum_packet_size(std::optional<uint32_t>)`
  takes the limit from the application, with the same name and meaning as
  `PahoTransport`'s.
- `EspMqttTransport::publish()` returns `false` without sending when
  `transport::encoded_publish_size()` exceeds the limit.
- The `esp32_tool_server` example reads the limit from
  `CONFIG_MCP_EXAMPLE_BROKER_MAX_PACKET_SIZE` (0 means no limit).

## Alternatives considered

- **Read esp-mqtt's private `server_resp_property_info`.** It means including
  `mqtt5_client_priv.h`, whose layout is not stable across ESP-IDF releases.
  A mismatch would read the wrong bytes with no error.
- **Ask esp-mqtt for a public getter.** It would fix this properly, but the
  port must work with the ESP-IDF releases already shipped. The setter still
  works if a getter appears later.
- **Derive a limit from `MCP_MAX_PAYLOAD_BYTES`.** That is this device's
  limit, not the broker's, so it does not prevent the disconnect.

## Consequences

- With the limit set, an oversized publish is refused and the connection
  stays up. Measured on an ESP32-S2 against a 512-byte broker: no
  disconnects, and `tools/call` and `server/discover` answered. The 700-byte
  `tools/list` reply was refused, so that client timed out.
- The application has to know the broker's limit. If it sets none, the
  behaviour is unchanged.
- `EspMqttTransport` grows by 8 bytes, to 4,872 B on `esp32s2`.
