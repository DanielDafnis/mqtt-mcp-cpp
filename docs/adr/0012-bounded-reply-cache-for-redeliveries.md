# ADR-0012: Answer redelivered requests from a bounded, expiring reply cache

- **Status:** Accepted
- **Date:** 2026-11-04
- **Related:** `include/mcp/transport/dedup_window.hpp`, `include/mcp/detail/record_ring.hpp`

## Context

Requests use QoS 1, which delivers at least once: after a reconnect, the
broker or client can deliver the same request again. Running a tool twice
(toggling a relay, moving a motor) is wrong. A table that grows per peer
contradicts the stateless design and could be exhausted by a hostile peer.

## Decision

`McpServer` owns a `transport::DedupWindow`. After `_meta` validation and
before dispatch, it looks up the key (requester device id, request id). On
a hit, the stored reply bytes are published again and the handler does
not run. After dispatch, the serialized reply is stored.

- The key keeps number and string ids apart (`1` and `"1"` differ). The
  requester comes from the response-topic property or the TopicPair
  request topic. A request with no identifiable requester is not cached.
- Entries expire after a TTL (30 s by default).
- Replies share one fixed byte buffer of `MCP_DEDUP_WINDOW_BYTES`
  (`detail::record_ring`). Each takes only its own size, and the oldest
  entries are dropped first.
- It fails open: a reply too large to store is still sent, and a repeat of
  that request runs again.

## Alternatives considered

- **Rely on the broker.** Tests show Mosquitto, EMQX and HiveMQ all
  forward a reconnected client's retransmission again.
- **Fixed slots of payload size.** Each slot reserves the largest
  possible reply, which costs far more RAM for the same number of entries.

## Consequences

- Repeated deliveries within the TTL are idempotent. This is not replay
  protection: a deliberate replay after the TTL or after eviction runs
  again.
- Cache memory is a fixed budget, independent of how many peers exist.
