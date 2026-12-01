# ADR-0011: Validate `_meta` once before dispatch, and stamp results once after

- **Status:** Accepted
- **Date:** 2026-11-04
- **Related:** `include/mcp/protocol/request_context.hpp`, `include/mcp/protocol/result.hpp`, `include/mcp/core/dispatcher.hpp`

## Context

Under MCP 2026-07-28, every request carries its own protocol version and
client capabilities, and every result carries `resultType` and, by
convention, the server's identity. Validating and stamping inside each
handler would duplicate that logic and let handlers forget it.

## Decision

`McpServer::handle_message()` runs a fixed pipeline:

1. Reject a payload over `MCP_MAX_PAYLOAD_BYTES` with `-32600`.
2. Parse JSON-RPC. Answer an invalid message with its parse error, ignore
   a notification after dispatching it, and drop a stray response.
3. `protocol::parse_context()` validates `params._meta`. Missing params,
   missing `_meta` or missing `clientCapabilities` gives `-32602`; an
   unsupported version gives `-32022`. Optional fields that are malformed
   are treated as absent. The result is a `RequestContext`, valid only for
   that request.
4. Check the reply cache (ADR-0012).
5. `core::Dispatcher::dispatch()` checks the method's required client
   capabilities (a bitmask, `ClientCapabilitySet`; `-32021` when one is
   missing), then calls the handler.
6. `protocol::stamp_result()` adds `resultType: "complete"` and
   `_meta.serverInfo` to every successful result, unless the handler has
   already set them. Error responses are left unchanged.

Every server registers `server/discover` and `subscriptions/listen`
automatically.

## Alternatives considered

- **Validate in each handler.** Duplicated code, and custom methods would
  inevitably skip it.
- **Cache client capabilities per peer.** This is the per-peer state the
  stateless revision removed (ADR-0001).

## Consequences

- Handlers only ever see valid requests, and custom methods registered on
  `dispatcher()` get the same checks.
- Method names are stored in fixed `MCP_MAX_METHOD_NAME_LEN` strings,
  which must fit the longest name (`resources/templates/list`).
