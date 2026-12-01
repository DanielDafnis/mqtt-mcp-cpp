# ADR-0026: Build a tool once when registering it, and pass it on by reference

- **Status:** Accepted
- **Date:** 2026-11-11
- **Related:** ADR-0021, `include/mcp/node/mcp_server.hpp`, `src/node/mcp_server.cpp`,
  `include/mcp/protocol/tool_registry.hpp`

## Context

In the embedded profile a `protocol::Tool` is about 1.1 KB, because its name
and description are fixed-capacity strings, and a `SchemaBuilder` is about
1.3 KB. The `add_tool()` overloads forwarded to each other by value: the
no-argument form built a `SchemaBuilder`, the schema form built the JSON, the
JSON form built a `Tool`, and `add_tool(Tool, ToolHandler)` and
`register_tool(Tool, ToolHandler)` each took another copy. Each layer kept its
copy in its own stack frame while `tools_list_fits()` ran below them.
Measured with `-fcallgraph-info=su` for `esp32s2`, the deepest `add_tool()`
path was 10,144 B, which overflowed the examples' 12 KB main task stack.

## Decision

- Every template `add_tool()` overload wraps the handler and calls one private,
  out-of-line `McpServer::add_described_tool()`. That function builds the
  `Tool` in place, with no `String` or `Text` temporaries, and passes it on by
  reference. The no-argument form builds its empty object schema directly
  instead of through a `SchemaBuilder`.
- `ToolRegistry::register_tool()` takes `Tool&&` and `ToolHandler&&`, and
  constructs the entry directly in its slot.

## Alternatives considered

- **Raise the stack size in the examples.** It hides the cost from every user,
  who would hit it again in their own `app_main`.
- **Mark the overloads always-inline.** The frames would merge, but only at the
  compiler's discretion and optimisation level.

## Consequences

- The deepest `add_tool()` path is 6,496 B on `esp32s2`, measured the same way.
- Callers of `register_tool()` must pass rvalues, normally with `std::move()`.
- The public `add_tool()` signatures are unchanged.
  `add_tool(Tool, ToolHandler)` still takes its arguments by value, for callers
  who build a `Tool` themselves.
