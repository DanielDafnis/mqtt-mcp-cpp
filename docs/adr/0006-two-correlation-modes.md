# ADR-0006: Correlate requests and replies in one of two modes

- **Status:** Accepted
- **Date:** 2026-11-04
- **Related:** `include/mcp/transport/correlator.hpp`, ADR-0005, ADR-0007

## Context

MQTT is publish/subscribe and has no built-in request/response. A
responder must learn where to send its reply, and a requester must match
each reply to the call that caused it. MQTT 5 offers response-topic and
correlation-data properties for this, but some embedded clients (for
example lwIP's) speak only MQTT 3.1.1.

## Decision

`transport::CorrelationMode` has two values, fixed per node at
construction:

- **`Mqtt5Properties` (default).** A request is published to
  `mcp/<target>/rpc/request` with the response-topic property set to
  `mcp/<self>/rpc/response` and the correlation data set to the request
  id. The responder replies to whatever response topic it receives.
- **`TopicPair`.** The requester appends its own id to the request topic
  (`.../rpc/request/<self>`), and the responder replies on
  `mcp/<requester>/rpc/response/<responder>`. No properties are needed.

In both modes the JSON-RPC id is what matches a reply to its request:
`RequestCorrelator` keeps a table of pending calls keyed by id, holding
each call's callback and deadline (at most `MCP_MAX_PENDING_REQUESTS`). A
reply whose id is not pending is ignored.

Every request carries an MQTT 5 message expiry equal to its timeout,
rounded up to whole seconds, so a broker drops requests nobody can still
use.

## Alternatives considered

- **MQTT 5 only.** It excludes 3.1.1-only clients, a common case on small
  devices.
- **Match replies by correlation data alone.** It works only in MQTT 5
  mode. The JSON-RPC id works in both.

## Consequences

- Both peers of a call must use the same mode. A node does not detect a
  peer's mode.
- On the server side, `reply_target()` prefers a response-topic property
  and otherwise falls back to the TopicPair reply topic.
- TopicPair has unit and conformance tests but no hardware peer that uses
  it yet.
