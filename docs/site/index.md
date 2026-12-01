# mqtt-mcp-cpp

:::{raw} html
<div class="hero"><p class="lead">The Model Context Protocol over MQTT 5, in C++17. The same library runs on a
Linux machine and on a microcontroller with a few tens of kilobytes of RAM, so the devices on one broker can
offer tools to each other and call them.</p></div>
:::

## The idea in one minute

The [Model Context Protocol](https://modelcontextprotocol.io/) (MCP) is a small
JSON-RPC protocol for one program to offer **tools** to another: named
functions with a description and a typed list of arguments. A caller asks a
server what tools it has, then calls one and gets a result back. MCP also
covers **resources** (data a server lets others read) and **prompts** (reusable
message templates).

MCP is normally carried over stdio or HTTP. Both assume the caller can reach
the server directly. A lot of hardware cannot be reached that way: a sensor
behind a home router, a board that sleeps most of the day, a machine on a
factory network. What those devices usually do have is an outbound connection
to an **MQTT broker**.

This library carries MCP over that broker. Every device connects out to the
broker and nothing else. Devices never connect to each other, and none of them
needs an open port, a fixed address or an HTTP server.

```{mermaid} Devices only share a broker. Any of them can serve tools, call tools, or both.
flowchart LR
    PC["Linux PC<br/>calls tools"]
    SBC["Raspberry Pi<br/>serves and calls"]
    Broker(("MQTT 5<br/>broker"))
    ESP["ESP32<br/>serves set_led"]
    MCU["Other microcontroller<br/>your own port"]
    PC <--> Broker
    SBC <--> Broker
    Broker <--> ESP
    Broker <--> MCU
```

## What a call looks like

Each device has an id, such as `esp32-led`, and a few MQTT topics under
`mcp/<device>/`. To call a tool, the caller publishes one JSON-RPC request to
the target's request topic and says where the reply should go. The target runs
the tool and publishes the reply there.

```{mermaid} One tool call: two MQTT messages through the broker.
sequenceDiagram
    participant PC as PC (tool_client)
    participant B as Broker
    participant ESP as ESP32 (esp32-led)
    PC->>B: PUBLISH mcp/esp32-led/rpc/request<br/>tools/call set_led {"on": true}<br/>reply to mcp/tool-client/rpc/response
    B->>ESP: deliver the request
    Note over ESP: runs the handler,<br/>drives the GPIO
    ESP->>B: PUBLISH mcp/tool-client/rpc/response<br/>result "on"
    B->>PC: deliver the reply
```

A device also leaves a few **retained** messages on the broker that describe
it: whether it is online, what it supports and which tools it has. A newcomer
subscribes and learns all of this without sending a request.
[How it works](concepts/how-it-works.md) covers the topics, discovery and
delivery rules.

## In code

A device that serves a tool:

```cpp
mcp::McpNode node("esp32-led", mcp::CorrelationMode::Mqtt5Properties, transport, clock, server_info);

const mcp::AddToolResult added =
    node.add_tool("set_led", "Turns the LED on or off.",
                  mcp::schema().required("on", mcp::boolean("true = on, false = off")),
                  [](const mcp::ToolArgs& args) {
                      set_led(args.get_bool("on"));
                      return "done";
                  });
```

Another device calling it:

```cpp
const bool sent = node.call_tool("esp32-led", "set_led", mcp::args().set("on", true),
                                 std::chrono::seconds(3), [](const mcp::ToolCallResult& result) {
                                     std::cout << (result.ok() ? result.text() : result.error_message()) << "\n";
                                 });
```

## Why it fits a microcontroller

MCP's 2026-07-28 revision is **stateless**: there is no session and no
handshake, and every request carries what the server needs to answer it. A
device therefore keeps nothing per caller. Its memory use depends on how many
requests are in flight, not on how many peers exist.

The library is built around that:

- **Fixed memory.** In the embedded profile every container has a fixed
  capacity, and a request allocates nothing from the heap. Anything that does
  not fit is refused and reported, never truncated.
- **No exceptions and no RTTI** in the core.
- **One portable core, thin ports.** The protocol code knows nothing about a
  particular MQTT client or JSON library. A port for a new MQTT client is
  about 150 lines.

Measured on an ESP32-S2 with no external RAM, over WiFi:

```{stat-tiles}
254,102 | Requests served | in one 18-hour run
0 | Wrong replies | every reply checked
17 of 17 | Broker restarts recovered | with no help
64 ms | Median tool call | Nagle off on the broker
68 KB | Flash for the library | of an 878 KB image
0 | Heap allocations per request | embedded profile
```

[Measured on an ESP32-S2](reference/measurements.md) has the full results and
how they were taken.

## What it is not, yet

- **Pre-release.** The version is {{ release }}, and the API may change
  between minor versions until 1.0.
- **Desktop MCP clients cannot connect directly.** Applications such as Claude
  Desktop speak MCP over stdio or HTTP, not MQTT. Reaching these devices from
  one needs a small bridge, which is planned and not built. Today both ends of
  a call use this library, or another implementation of the
  [MQTT binding](docs/architecture/mqtt-binding.md).
- **Security comes from the broker.** The library adds no authentication of
  its own. Use TLS and per-device broker permissions outside a trusted
  network; see [Brokers and security](guides/broker.md).

## Where to go next

:::{raw} html
<div class="cards">
<a class="card" href="guides/getting-started.html"><strong>Getting started</strong><span>Build on Linux and make your first call in five minutes.</span></a>
<a class="card" href="guides/esp32.html"><strong>ESP32</strong><span>Switch an LED on a board from your PC.</span></a>
<a class="card" href="concepts/how-it-works.html"><strong>How it works</strong><span>Topics, discovery, delivery and what stateless means.</span></a>
<a class="card" href="concepts/architecture.html"><strong>Architecture</strong><span>The core, the ports, the two profiles and the threading rule.</span></a>
<a class="card" href="reference/limits.html"><strong>Configuration</strong><span>Build options and every memory limit.</span></a>
<a class="card" href="api/index.html"><strong>API reference</strong><span>Every public class and function.</span></a>
</div>
:::

```{toctree}
:hidden:
:caption: Start here

Introduction <self>
guides/getting-started
guides/esp32
```

```{toctree}
:hidden:
:caption: Concepts

concepts/how-it-works
concepts/architecture
```

```{toctree}
:hidden:
:caption: Guides

guides/serving-tools
guides/calling-tools
guides/resources-and-prompts
guides/broker
guides/porting
guides/testing
```

```{toctree}
:hidden:
:caption: Reference

reference/options
reference/limits
reference/measurements
docs/architecture/mqtt-binding
api/index
```

```{toctree}
:hidden:
:caption: Project

CONTRIBUTING
SECURITY
```
