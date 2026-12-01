# Calling tools

## One call

```cpp
const bool sent =
    node.call_tool("esp32-led", "set_led", mcp::args().set("on", true), std::chrono::seconds(3),
                   [](const mcp::ToolCallResult& result) {
                       if (result.ok()) {
                           std::cout << "LED is " << result.text() << "\n";
                       } else {
                           std::cout << "failed: " << result.error_message() << "\n";
                       }
                   });
```

- `mcp::args()` starts the arguments object; chain `.set(name, value)`.
- The timeout is per call. It is also sent as the request's expiry, so the
  broker drops a request the target did not receive in time.
- `call_tool()` returns `false` if nothing was sent, for example because the
  target id is invalid. The callback does not run in that case.
- Otherwise the callback runs **exactly once**: when the reply arrives, or
  from `tick()` when the deadline passes.

## Reading the outcome

A call ends in one of four ways, and `ToolCallResult` tells them apart:

```{mermaid} Every call ends in exactly one of these.
flowchart LR
    Call["call_tool()"] --> Sent{"sent?"}
    Sent -->|no| False["returns false<br/>no callback"]
    Sent -->|yes| Wait["waiting"]
    Wait --> Ok["ok()<br/>the tool ran and succeeded"]
    Wait --> ToolErr["is_tool_error()<br/>the tool ran and reported a failure"]
    Wait --> Rpc["rpc_error()<br/>the device rejected the request"]
    Wait --> Local["failure()<br/>no reply: Timeout, TransportError, ..."]
```

| Accessor | Meaning |
| --- | --- |
| `ok()` | The tool ran and succeeded |
| `text()` | The first text block of the reply |
| `content()` | All content blocks, as a JSON array |
| `structured_content()` | The tool's structured result, if it sent one |
| `is_tool_error()` | The tool ran and reported a failure; `text()` has its message |
| `rpc_error()` | The JSON-RPC error the device replied with, such as `-32602` for an unknown tool |
| `failure()` | Why no reply arrived |
| `error_message()` | A readable reason for any call that did not succeed |

The local failures:

| `LocalFailure` | Meaning |
| --- | --- |
| `Timeout` | The deadline passed with no reply |
| `TransportError` | The port could not send |
| `MalformedReply` | A reply arrived but could not be parsed |
| `Cancelled` | The caller withdrew the request |
| `CapacityExceeded` | `MCP_MAX_PENDING_REQUESTS` calls were already waiting, or the request did not fit |

A local failure is never dressed up as an error from the peer. If
`rpc_error()` is set, the device really sent it.

## The run loop and `tick()`

Timeouts fire from `tick()`. It returns how long the loop may wait before the
next deadline:

```cpp
while (running) {
    inbox.wait(node.tick().value_or(std::chrono::milliseconds(200)));
    inbox.drain([&](const mcp::transport::MqttMessage& message) { node.route(message); });
}
```

On an ESP32 use `MessageTask::run_tick(node)` instead; see [ESP32](esp32.md).

## Finding out what a device offers

Before calling, a program can read a device's retained documents, with no
request sent:

```cpp
node.subscribe_presence([](const mcp::protocol::PeerPresence& peer) {
    std::cout << peer.device_id << " speaks MCP " << peer.protocol_version << "\n";
});
node.subscribe_tools([](const mcp::String& device_id, const mcp::json::Value& document) {
    std::cout << device_id << " offers: " << document.dump() << "\n";
});
```

`subscribe_capabilities()`, `subscribe_resources()` and `subscribe_prompts()`
work the same way. The callbacks receive every device's documents, this
node's included. The node keeps no list of peers.

To ask a device directly, or to send any other MCP request, use `call()` with
a `jsonrpc::Request`.

## A program that only calls

A program with no tools of its own can use `McpClient` without a server role.
`examples/tool_client` does:

```{literalinclude} ../examples/tool_client/main.cpp
:language: cpp
:start-at: // A device that only calls tools
:end-before: const std::string capability_topic
```

## Threading

Call `call_tool()` from the node's message thread: the run loop on Linux, or a
job posted with `MessageTask::post()` on an ESP32. Callbacks run on that same
thread.
