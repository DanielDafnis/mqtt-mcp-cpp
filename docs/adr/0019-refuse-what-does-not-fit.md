# ADR-0019: Refuse input that exceeds a limit instead of truncating it

- **Status:** Accepted
- **Date:** 2026-11-04
- **Related:** `include/mcp/config.hpp`, `src/node/mcp_server.cpp`, `src/protocol/tool_registry.cpp`

## Context

Fixed-capacity strings truncate on assignment (ADR-0004). Silently
truncated input is dangerous: a cut-off JSON payload fails to parse in
confusing ways, and a cut-off tool description changes what a caller
thinks the tool does.

## Decision

Where a limit is exceeded, the operation is refused visibly:

- An inbound request larger than `MCP_MAX_PAYLOAD_BYTES` is answered with
  `-32600` before parsing. The ESP-IDF port drops an oversized message
  during reassembly instead of truncating it.
- `register_tool()` refuses a tool whose title or description does not fit
  (`MCP_MAX_TOPIC_LEN`, or `MCP_MAX_DESCRIPTION_LEN`, which is
  `mcp::Text`, its own size). It also refuses an invalid name and a new
  tool past `MCP_MAX_TOOLS`.
- A tool result with more than `MCP_MAX_CONTENT_BLOCKS` blocks becomes an
  `isError` result.
- Registration calls, `begin_request()`, `add_connect_publish()` and
  `UserProperties::add()` return `false` or `nullopt`. Pending-table
  overflow resolves the call with `CapacityExceeded`.
- `static_string::overflowed()` and `dump_to()`'s needed-size return let
  callers detect truncation.

`PahoTransport` sends a maximum packet size to the broker derived from the
payload limit. It also refuses publishes larger than the broker's CONNACK
limit, so an oversized publish cannot get the connection dropped.

## Alternatives considered

- **Truncate silently.** This gives wrong behaviour that is hard to
  diagnose.
- **Allocate past the limit.** This defeats the bound.

## Consequences

- Every limit has a tested rejection path, and hostile input cannot grow
  memory.
- Some convenience accessors still truncate by design: `ToolArgs::get_string()`
  and `ToolCallResult::text()` return `mcp::String`.
