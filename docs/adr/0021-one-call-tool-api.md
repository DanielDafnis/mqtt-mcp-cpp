# ADR-0021: Offer a one-call tool API with schema validation, behind one umbrella header

- **Status:** Accepted
- **Date:** 2026-11-04
- **Related:** `include/mcp/mcp.hpp`, `include/mcp/protocol/tool.hpp`, `include/mcp/protocol/schema.hpp`

## Context

Serving or calling a tool through the raw API means building JSON schemas,
JSON-RPC requests and `_meta` by hand. Most users only want to say "this
device has tool X" and "call tool X on device Y".

## Decision

- `McpNode::add_tool(name, description, schema, handler)` (with overloads
  for a raw JSON schema, no arguments, or a full `protocol::Tool`)
  registers a tool in the server's built-in registry. Once the node has
  started, it also republishes the tools document.
- `protocol::make_tool_handler()` adapts handlers taking
  `(const ToolArgs&)`, `(const RequestContext&, const ToolArgs&)`, the raw
  `(context, json)` form or no arguments. A handler may return a
  `ToolResult` or any string. Unsupported shapes fail with a
  `static_assert`.
- `mcp::schema().required(...).optional(...)` builds an object schema.
  `tools/call` checks arguments against it before calling the handler.
  The validator covers a subset of JSON Schema: `type`, `properties`,
  `required`, `items` and `enum`. A mismatch becomes an `isError` result,
  not a JSON-RPC error. A declared `outputSchema` is checked against the
  handler's `structuredContent` the same way.
- `McpNode::call_tool(target, name, args, timeout, callback)` sends
  `tools/call` and delivers a `ToolCallResult` (ADR-0008).
- `#include "mcp/mcp.hpp"` brings in the whole public API and short names
  (`mcp::McpNode`, `mcp::boolean()`, `mcp::args()`, ...).

Every public declaration under `include/` has a Doxygen comment.

## Alternatives considered

- **Only the raw API.** It is correct but verbose, and easy to get wrong.

## Consequences

- A tool server is a few lines (`examples/echo_server`).
- The validator is deliberately small. Unsupported keywords are ignored,
  not enforced.
- Unknown tools get `-32602`. `tools/list` rejects a cursor, since nothing
  is paginated.
