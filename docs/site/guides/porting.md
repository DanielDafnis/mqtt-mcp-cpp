# Writing a port

A port adapts one MQTT client library to the core. The two in the repository,
for Eclipse Paho and for ESP-IDF's esp-mqtt, are about 150 lines each. A port
that needs much more than that usually means something belongs in the core's
interface instead.

## The interface

```cpp
class ITransport {
public:
    virtual bool publish(const MqttPublish& message) = 0;
    virtual void subscribe(std::string_view topic_filter) = 0;
    virtual void unsubscribe(std::string_view topic_filter) = 0;
    virtual void set_message_handler(MessageHandler handler) = 0;
};
```

```{mermaid} A port translates between the core's two message types and the client library.
flowchart LR
    Core["Core"] -->|"MqttPublish"| Port["Your port"]
    Port -->|"client.publish(...)"| Lib["MQTT client library"]
    Lib -->|"on message"| Port
    Port -->|"MqttMessage"| Core
```

## What a port must do

- **`publish()`** sends one message with the given topic, payload, QoS and
  retain flag. On an MQTT 5 client it also sets the response topic,
  correlation data, message expiry and user properties when present. It
  returns `false` if the client refused the message and must never throw. The
  payload is a view that is only valid until `publish()` returns, so copy it
  if the client queues.
- **`subscribe()`** and **`unsubscribe()`** pass a topic filter through, at
  QoS 1.
- **`set_message_handler()`** stores the callback. For every inbound message
  the port fills an `MqttMessage` (topic, payload, retain flag, and on MQTT 5
  the response topic, correlation data and user properties) and calls it.
- **Enforce the limits.** Drop an inbound message larger than
  `MCP_MAX_PAYLOAD_BYTES`, and read at most `kMaxInboundUserProperties` user
  properties.
- **Respect the broker's maximum packet size** if the client exposes it:
  compare `encoded_publish_size(message)` with it and refuse a publish that is
  too large, because a broker drops the connection over one.

## What a port must not do

- **Connect, reconnect, or configure TLS.** The application owns the client
  and its connection. It tells `ConnectionManager` about connection changes
  with `on_connected()` and `on_disconnected()`, and `ConnectionManager`
  restores subscriptions and retained documents.
- **Parse payloads.** The core does that.
- **Change the core.** If a port cannot be written without a core change, the
  interface is wrong; open an issue.

## Threads

Say in the port's header which thread calls the message handler. A node must
be used from one thread, so if the client library delivers on its own thread,
give the port a helper that moves work onto one thread, as `Inbox` (Paho) and
`MessageTask` (ESP-IDF) do.

## MQTT 3.1.1 clients

A client with no MQTT 5 properties still works: use
`CorrelationMode::TopicPair`, and leave the response topic, correlation data,
expiry and user properties unset.

## Testing a port

Build the core with `-DMCP_PROFILE_EMBEDDED=ON` on your desktop first; the
whole test suite runs there against the fixed-capacity containers.
`tests/paho/` and `tests/integration/` show how a port is tested against a
real broker. `cmake/arm-none-eabi.cmake` is a toolchain file for checking that
the core cross-compiles.

Where the port lives: `src/port/<name>/`, with its public header under
`src/port/<name>/include/mcp/port/`. Only that header may name the client
library.
