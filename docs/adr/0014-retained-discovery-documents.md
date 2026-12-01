# ADR-0014: Announce devices with retained presence, capability and tools documents

- **Status:** Accepted
- **Date:** 2026-11-04
- **Related:** `include/mcp/node/presence.hpp`, `include/mcp/node/capability.hpp`, `include/mcp/protocol/presence.hpp`

## Context

A device joining the mesh needs to find the other devices and their tools
without first sending requests to unknown addresses. MQTT's retained
messages give late subscribers the latest value on a topic, and the Last
Will lets the broker announce a crash.

## Decision

`McpNode::start()` publishes three retained documents with QoS 1:

- **Presence** on `mcp/<device>/presence`: device id, component type,
  implementation, protocol version and capability topic. It also carries
  an `mcp-component-type` user property. `presence_offline()` (an empty
  retained payload, which deletes the message) is meant to be the
  connection's Last Will and to be published on a clean shutdown.
- **Capability** on `mcp/<device>/capability`: the bare `server/discover`
  result. There is no JSON-RPC envelope, since no request exists.
- **Tools** on `mcp/<device>/tools`: the bare `tools/list` result,
  published once tools exist and republished on every `add_tool()` after
  `start()`.

The capability and tools documents are cacheable results. Their `ttlMs`
also becomes the publish's MQTT message expiry, rounded down to whole
seconds. A result marked `cacheScope: "private"` is published empty, so it
is never retained.

`subscribe_presence()`, `subscribe_capabilities()` and `subscribe_tools()`
report every device's documents through the `mcp/+/...` wildcards and keep
no peer table. A presence document whose `deviceId` differs from its topic
is dropped.

## Alternatives considered

- **Discover by sending `server/discover` to each device.** This needs to
  know the device ids first, and costs one round trip per device.

## Consequences

- Discovery is a subscription, and no state is kept per peer.
- **Known gap, closed by ADR-0035:** the documents expired after their
  TTL (60 s by default), and nothing republished them on a timer. Only
  `start()`, `add_tool()` and a reconnect replay (ADR-0013) refreshed
  them, so a device that subscribed more than a minute after a peer's last
  refresh did not see that peer. ADR-0035 removes the expiry.
- Presence is self-reported. The topic is the real address.
