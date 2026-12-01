# ADR-0008: Report local failures separately from JSON-RPC errors

- **Status:** Accepted
- **Date:** 2026-11-04
- **Related:** `include/mcp/transport/correlator.hpp`, `include/mcp/node/mcp_client.hpp`

## Context

A call can fail in two different ways. The peer can answer with a JSON-RPC
error, or no answer can arrive at all: a timeout, a refused publish, a
full pending table, or a cancellation. Encoding the second kind as fake
JSON-RPC errors would need invented error codes, and the ranges
`-32000..-32099` belong to legacy use and the MCP spec.

## Decision

A call's outcome is `RequestCorrelator::Outcome =
std::variant<jsonrpc::Response, LocalFailure>`. `LocalFailure` is
`Timeout`, `TransportError`, `MalformedReply`, `Cancelled` or
`CapacityExceeded`. Each callback receives exactly one outcome, exactly
once.

`node::ToolCallResult` wraps the outcome for tool calls. It exposes
`ok()`, `failure()`, `rpc_error()`, `is_tool_error()` (a result with
`isError: true`) and `error_message()`, so callers can tell all three
cases apart.

## Alternatives considered

- **Synthesize JSON-RPC errors for local failures.** This needs reserved
  codes the project must not invent, and a caller could not tell "the
  peer refused" from "the peer never answered".

## Consequences

- Callers handle three distinct outcomes: a result, a peer error, or a
  local failure.
- `McpClient::cancel()` resolves a call locally with `Cancelled`. No
  `notifications/cancelled` is sent on the wire.
