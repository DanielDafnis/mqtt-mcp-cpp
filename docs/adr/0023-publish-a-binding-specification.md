# ADR-0023: Publish a normative MQTT binding specification with conformance tests

- **Status:** Accepted
- **Date:** 2026-11-04
- **Related:** `docs/architecture/mqtt-binding.md`

## Context

MCP defines stdio and HTTP transports, not MQTT. Other implementations (in
other languages, on other devices) need to interoperate with this one
without reading its source. Without a written contract, the wire format
is whatever the code happens to do.

## Decision

`docs/architecture/mqtt-binding.md` is the normative MCP-over-MQTT binding.
It covers topics, correlation, discovery, QoS, message expiry,
de-duplication, cancellation and security, using RFC 2119 keywords and
numbered requirements (`B1.1`, ...). It is versioned separately from the
library.

Conformance tests cover the requirements section by section. Items marked EXEMPT (for example cancellation,
specified but not implemented) say why.

## Alternatives considered

- **Let the code be the specification.** Other implementers would have to
  reverse-engineer it, and accidental changes would go unnoticed.

## Consequences

- Wire-format changes are deliberate: they need a binding update, a
  version bump and tests.
- The document must be kept in step with the code. Resources and prompts
  have no conformance items yet.
