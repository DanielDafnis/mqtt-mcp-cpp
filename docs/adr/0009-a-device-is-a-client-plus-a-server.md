# ADR-0009: Model a device as a client role plus a server role sharing one transport

- **Status:** Accepted
- **Date:** 2026-11-04
- **Related:** `include/mcp/node/mcp_node.hpp`, `include/mcp/node/mcp_client.hpp`, `include/mcp/node/mcp_server.hpp`

## Context

In a mesh, most devices both serve tools and call other devices' tools.
MCP defines distinct client and server roles, each with its own message
flow. Some devices only call, and some only serve.

## Decision

The node layer has three classes:

- `McpServer` answers requests addressed to this device. It owns a
  `core::Dispatcher`, the built-in tool registry and the reply cache
  (ADR-0012), and returns the reply publish from `handle_message()`.
- `McpClient` sends requests through a `RequestCorrelator` and resolves
  their replies.
- `McpNode` composes one of each over a single `ITransport`. `start()`
  subscribes to both topic filters, installs `route()` as the message
  handler, and publishes the discovery documents (ADR-0014).
  `route()` sends each message to the client, the server, or a discovery
  callback, judging by topic alone.

`McpServer` and `McpClient` can be used on their own. None of the classes
is thread-safe.

## Alternatives considered

- **One bidirectional peer object.** It mixes two state machines, and a
  client-only device would carry the server's memory (and the reverse).

## Consequences

- A tools-only device that registers everything before `start()` can let
  the port's thread call `route()` directly.
- A node that also makes calls must queue inbound messages from the
  client's thread and call `route()` from its own loop, as
  `examples/tool_client` does.
- Each role holds its own payload buffer, so a device that never calls
  out still pays for `McpClient`'s buffer.
