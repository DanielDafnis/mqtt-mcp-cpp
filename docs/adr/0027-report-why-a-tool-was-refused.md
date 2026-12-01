# ADR-0027: Report why a tool was refused, in a one-byte result

- **Status:** Accepted
- **Date:** 2026-11-11
- **Related:** ADR-0019, ADR-0024, ADR-0025, `include/mcp/protocol/tool_registry.hpp`,
  `include/mcp/node/mcp_server.hpp`, `src/node/mcp_server.cpp`

## Context

`add_tool()` and `register_tool()` returned `bool`. A `false` could mean any of
six things: a bad name, a bad schema, text over its limit, no free slot, a
`tools/list` reply too large for the payload, or JSON memory exhausted while
building it. On a device whose only output is a serial log, the caller could
not tell which limit to raise or which tool to change.

## Decision

- `protocol::AddToolError` is a `std::uint8_t` enum naming each reason, with
  `None` for success. `protocol::to_string()` names one for logs.
- `protocol::AddToolResult` wraps it in one byte. Its `explicit operator bool`
  is true on success, and `error()` returns the reason. Every `add_tool()`
  overload and `ToolRegistry::register_tool()` returns it.
- `ToolRegistry::check()` runs the registry's own checks without adding
  anything. `McpServer` runs it before building the list, so a cheap reason
  wins over `ListTooLarge`.
- `McpServer::tools_list_fits()` separates `ListTooLarge` (the text overflowed
  the payload) from `JsonMemoryFull` (the JSON lost data first).

## Alternatives considered

- **A plain `enum class` return.** `if (!add_tool(...))` would stop compiling,
  since an enum class has no `!`.
- **Keep `bool` and add a `last_add_tool_error()` accessor.** It is state the
  caller has to remember to read, and it is wrong once two tasks add tools.
- **Return an error string.** It costs more than a byte and cannot be compared
  reliably.

## Consequences

- The result is returned in a register like `bool`, so stack and RAM use are
  unchanged. The deepest `add_tool()` path on `esp32s2` is still 6,496 B.
- `if (add_tool(...))`, `!add_tool(...)`, `&&` and `?:` keep compiling.
  `bool ok = add_tool(...)` and returning the result from a `bool` function
  do not, so such callers need `static_cast<bool>()`.
