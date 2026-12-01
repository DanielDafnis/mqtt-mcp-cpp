# ADR-0001: Implement MCP 2026-07-28 from the spec, and only that revision

- **Status:** Accepted
- **Date:** 2026-11-04
- **Related:** `include/mcp/protocol/types.hpp`, `src/protocol/request_context.cpp`

## Context

MCP 2026-07-28 made the protocol stateless. There is no `initialize`
handshake, no session and no `ping`; every request carries its protocol
version, client capabilities and client info in `params._meta`. Servers
implement `server/discover` instead. Earlier revisions are stateful, and
supporting both would mean per-peer session state, which a microcontroller
serving many peers cannot afford.

Existing C++ MCP libraries target earlier revisions, assume stdio or HTTP,
or are tied to one platform.

## Decision

The project implements JSON-RPC 2.0 and MCP itself, from the specification,
and depends on no MCP implementation. Generic libraries (an MQTT client, a
JSON library) are allowed.

It supports exactly one revision, `protocol::kProtocolVersion =
"2026-07-28"`. A request naming any other version is answered with
`-32022` (`UnsupportedProtocolVersion`). Every outgoing request carries the
standard `_meta` keys, added by `protocol::inject_request_meta()`.

Out of scope: tasks, completion, pagination, progress, elicitation (the
multi round-trip `input_required` pattern), and the deprecated Roots,
Sampling and Logging features. `ResultType::InputRequired` is parsed but
nothing produces it.

## Alternatives considered

- **Adapt an existing SDK.** None is embedded-friendly or MQTT-based, and
  their types would leak into the core.
- **Support 2025-11-25 as well.** It needs an `initialize` handshake and a
  session per peer, which contradicts the no-per-peer-state rule.

## Consequences

- No state is kept per peer, so memory does not grow with the number of
  peers.
- Peers on an older revision cannot talk to this library at all.
- The next spec revision will need a deliberate review of every method,
  `_meta` key and error code in `protocol/types.hpp`.
