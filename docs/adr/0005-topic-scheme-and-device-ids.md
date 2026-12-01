# ADR-0005: Address devices with an `mcp/<device>/...` topic scheme and a validated `DeviceId`

- **Status:** Accepted
- **Date:** 2026-11-04
- **Related:** `include/mcp/transport/topic_scheme.hpp`, `include/mcp/transport/device_id.hpp`

## Context

MQTT has no addresses, only topics. Each device needs a stable place to
receive requests and replies and to announce itself. A device id
containing `/`, `+`, `#` or `$` could rewrite the topic structure or
subscribe to far more than intended.

## Decision

Device ids match `[A-Za-z0-9_-]{1,64}`. `transport::DeviceId` is a type
that holds only a valid id. An object built from an invalid id stays
inert: it never subscribes, publishes or replies.

Every topic is built and parsed in `topic_scheme.cpp` and nowhere else:

| Topic | Use |
| --- | --- |
| `mcp/<device>/rpc/request` | requests to a device (MQTT 5 mode) |
| `mcp/<device>/rpc/request/<requester>` | requests to a device (TopicPair mode) |
| `mcp/<device>/rpc/response` | replies to a device (MQTT 5 mode) |
| `mcp/<device>/rpc/response/<responder>` | replies to a device (TopicPair mode) |
| `mcp/<device>/presence` | retained presence document |
| `mcp/<device>/capability` | retained `server/discover` result |
| `mcp/<device>/tools` | retained `tools/list` result |
| `mcp/<device>/res/<resource>` | resource-update notifications |

The parse functions validate every segment and reject extra segments.

A device id is an address, not an identity. `DeviceId` and
`protocol::Implementation` (the self-reported name and version) are
separate types, and neither authenticates anything. Access control is
the broker's job (ACLs and TLS).

## Alternatives considered

- **EMQX's "MCP over MQTT" topic scheme.** It is built around the older
  stateful MCP lifecycle (sessions, `initialize`), which 2026-07-28
  removed.
- **Plain strings for ids.** An unvalidated id could reach a topic, and an
  address could be mistaken for an identity.

## Consequences

- One subscription per role covers a device's traffic, and the
  `mcp/+/presence`-style wildcards discover every device.
- The longest topic built is 146 characters, which sets the minimum
  `MCP_MAX_TOPIC_LEN`.
- Changing a topic is a wire-format change for every implementation of the
  binding.
