# Architecture

The same protocol code has to run on a desktop and on a chip with tens of
kilobytes of RAM. Three choices make that possible: a portable core behind a
small transport interface, a JSON library chosen at build time, and two build
profiles.

## The core and the ports

```{mermaid} The core never names an MQTT client or a JSON library.
flowchart TB
    App["Your application<br/>tools, handlers, run loop"]
    subgraph Core["Core: include/mcp and src"]
        direction TB
        Node["McpNode = McpServer + McpClient"]
        Proto["MCP and JSON-RPC<br/>tools, resources, prompts, _meta"]
        Trans["MQTT logic<br/>topics, correlation, de-duplication, ConnectionManager"]
        Node --> Proto
        Node --> Trans
    end
    Port["A port, behind ITransport<br/>Paho · esp-mqtt · your own"]
    Json["A JSON library, behind json::Value<br/>nlohmann/json · ArduinoJson"]
    App --> Node
    Trans --> Port
    Proto --> Json
```

- **The core** parses and validates MCP messages, dispatches them to handlers,
  matches replies to requests and builds every topic. It is plain C++17 driven
  by callbacks. It has no threads, no sockets and no clock of its own.
- **A port** adapts one MQTT client to the four functions of `ITransport`:
  `publish`, `subscribe`, `unsubscribe` and `set_message_handler`. A port is
  about 150 lines. Connecting, TLS and credentials stay with the application,
  which already knows how its platform does them.
- **`json::Value`** hides the JSON library. No public header names one, so
  switching between nlohmann/json and ArduinoJson is a build option.

## The pieces you use

| Type | Role |
| --- | --- |
| `McpNode` | A device: a server role and a client role sharing one transport. Most applications use only this. |
| `McpServer` | Answers requests: tools, and optionally resources and prompts. |
| `McpClient` | Sends requests and matches the replies. A device that only calls tools can use it alone. |
| `ConnectionManager` | Wraps a port. Remembers subscriptions and retained documents and restores them after a reconnect. |
| `ITransport` | What a port implements. |
| `DeviceId` | A validated device address. |
| `IClock`, `SteadyClock` | Where the core gets time from, so tests can control it. |

`mcp/mcp.hpp` includes all of it and brings the common names into `mcp::`.

## Two profiles

| | Hosted (default) | Embedded (`MCP_PROFILE_EMBEDDED`) |
| --- | --- | --- |
| Containers | `std::string`, `std::vector`, `std::function` | Fixed-capacity types from `include/mcp/detail/` |
| Heap use per request | Allowed | None |
| Exceptions, RTTI | Not used by the core | Compiled out (`-fno-exceptions -fno-rtti`) |
| JSON backend | nlohmann/json | ArduinoJson with fixed pools |
| When something is too big | Refused at the same limits | Refused at the same limits |

The aliases `mcp::String`, `mcp::Vector`, `mcp::Map` and `mcp::Function` in
`mcp/config.hpp` switch between the two. Every capacity is a compile-time
limit; [Limits](../reference/limits.md) lists them. The embedded profile also
runs on a desktop, which is how it is tested without hardware.

The ESP-IDF component always builds the embedded profile.

## One thread per node

A node has no locks. The rule is:

1. Register tools, resources and prompts **before** the MQTT client starts.
2. After that, use the node from **one thread only**: the one that delivers
   its messages.

MQTT clients deliver messages on their own thread, so each port has a helper
that gets everything onto one thread.

```{mermaid} Linux with Paho: the inbox moves messages to your run loop.
flowchart LR
    PT["Paho's threads"] -->|"queue"| Inbox["Inbox"]
    Inbox -->|"drain()"| Loop["Your run loop<br/>node.route(), node.tick()"]
```

```{mermaid} ESP32 with esp-mqtt: your work is posted to the task that already runs the handlers.
flowchart LR
    Main["app_main or any task"] -->|"post(job), run_tick(node)"| MT["MessageTask"]
    MT --> Task["esp-mqtt task<br/>tool handlers and posted jobs"]
```

- **Paho:** `mcp::port::paho::Inbox` queues incoming messages and connection
  changes. Your run loop drains it and calls the node.
- **ESP32:** tool handlers already run on the esp-mqtt task.
  `mcp::port::esp_idf::MessageTask` posts your own work there: calls to other
  devices, and `tick()`. A device that only serves tools needs neither.

## Time: `tick()`

The library never sleeps and has no timer. `tick()` expires the calls whose
deadline has passed and returns how long the application may wait before
calling it again. A run loop calls `tick()`, waits that long or until a
message arrives, and repeats. Only a device that makes calls needs it.

## Refusals are results

Anything the library can refuse returns a small result object marked
`[[nodiscard]]`, so ignoring it is a compiler warning:

| Call | Result | Example refusal |
| --- | --- | --- |
| `add_tool()` | `AddToolResult` | `NoFreeSlot`, `ListTooLarge`, `InvalidName` |
| `start()`, `publish_capabilities()`, `install_resources()`, `install_prompts()` | `CatalogueResult` | `ToolsListTooLarge` |
| `call_tool()`, `call()` | `bool`, then the callback | `LocalFailure::CapacityExceeded` |

## Repository layout

| Path | Contents |
| --- | --- |
| `include/mcp/` | The public headers |
| `src/` | The core's sources |
| `src/port/paho/`, `src/port/esp_idf/` | The two ports, each with its own public header |
| `examples/` | `echo_server`, `tool_client`, `mesh_janitor` (Linux); `esp32_led`, `esp32_tool_server`, `esp32_ram_probe` (ESP-IDF) |
| `tests/` | Unit tests, `conformance/`, `fuzz/`, `integration/`, `package/` |
| `docs/architecture/mqtt-binding.md` | The binding specification |
| `docs/adr/` | Decision records: why each of these choices was made |
