# Architecture Decision Records

An ADR records one architecturally significant decision: what was decided,
why, what was given up, and what it constrains. `AGENTS.md` says what the
architecture is; ADRs say how it got that way.

## When to write one

Write one when a decision is hard to reverse, spans modules, changes the wire
format, adds or removes a dependency, or changes a public header. Bug fixes,
refactors with no interface change and naming choices belong in the commit
message.

## Conventions

- Copy `template.md` to `NNNN-imperative-title.md`, the next free number.
  Never reuse a number.
- One decision per file.
- Cite only files in this repository (code, tests, other ADRs, the
  [MQTT binding](../architecture/mqtt-binding.md)).
- Status is `Proposed`, `Accepted`, `Rejected`, `Deprecated` or
  `Superseded by ADR-NNNN`. Change an accepted decision by writing a new
  record that supersedes it.
- Add a row to the index below.

## Index

| # | Title | Status | Date |
| --- | --- | --- | --- |
| [0001](0001-target-mcp-2026-07-28-only.md) | Implement MCP 2026-07-28 from the spec, and only that revision | Accepted | 2026-11-04 |
| [0002](0002-portable-core-and-thin-ports.md) | Split the code into a portable core and thin ports behind `ITransport` | Accepted | 2026-11-04 |
| [0003](0003-hide-the-json-library-behind-json-value.md) | Hide the JSON library behind `json::Value`, chosen at build time | Accepted | 2026-11-04 |
| [0004](0004-two-build-profiles.md) | Build under a hosted or an embedded profile, with every container bounded | Accepted | 2026-11-04 |
| [0005](0005-topic-scheme-and-device-ids.md) | Address devices with an `mcp/<device>/...` topic scheme and a validated `DeviceId` | Accepted | 2026-11-04 |
| [0006](0006-two-correlation-modes.md) | Correlate requests and replies in one of two modes | Accepted | 2026-11-04 |
| [0007](0007-random-request-ids.md) | Mint request ids at random from an injectable `IRandom` | Accepted | 2026-11-04 |
| [0008](0008-local-failures-are-not-jsonrpc-errors.md) | Report local failures separately from JSON-RPC errors | Accepted | 2026-11-04 |
| [0009](0009-a-device-is-a-client-plus-a-server.md) | Model a device as a client role plus a server role sharing one transport | Accepted | 2026-11-04 |
| [0010](0010-one-tick-entry-point.md) | Drive timeouts from one `tick()` call that reports how long to wait | Accepted | 2026-11-04 |
| [0011](0011-validate-meta-before-dispatch.md) | Validate `_meta` once before dispatch, and stamp results once after | Accepted | 2026-11-04 |
| [0012](0012-bounded-reply-cache-for-redeliveries.md) | Answer redelivered requests from a bounded, expiring reply cache | Accepted | 2026-11-04 |
| [0013](0013-connection-manager-replays-state.md) | Replay subscriptions and retained publishes from a `ConnectionManager` decorator | Superseded by ADR-0029 | 2026-11-04 |
| [0014](0014-retained-discovery-documents.md) | Announce devices with retained presence, capability and tools documents | Accepted | 2026-11-04 |
| [0015](0015-subscriptions-listen-single-reply.md) | Answer `subscriptions/listen` with one reply and grant only what retained topics deliver | Superseded by ADR-0030 | 2026-11-04 |
| [0016](0016-resources-and-prompts-are-optional.md) | Make resources and prompts optional, registry-based feature groups | Accepted | 2026-11-04 |
| [0017](0017-publish-payloads-are-views.md) | Pass publish payloads as views into buffers their builders own | Accepted | 2026-11-04 |
| [0018](0018-pack-variable-length-records.md) | Pack variable-length records into fixed byte budgets | Accepted | 2026-11-04 |
| [0019](0019-refuse-what-does-not-fit.md) | Refuse input that exceeds a limit instead of truncating it | Accepted | 2026-11-04 |
| [0020](0020-pool-the-arduinojson-state.md) | Take the ArduinoJson backend's state from fixed pools | Accepted | 2026-11-04 |
| [0021](0021-one-call-tool-api.md) | Offer a one-call tool API with schema validation, behind one umbrella header | Accepted | 2026-11-04 |
| [0022](0022-packaging-and-ports-build.md) | Build the Paho port by default, and ship as a CMake package and an ESP-IDF component | Accepted | 2026-11-04 |
| [0023](0023-publish-a-binding-specification.md) | Publish a normative MQTT binding specification with conformance tests | Accepted | 2026-11-04 |
| [0024](0024-report-lost-json-data.md) | Report JSON memory exhaustion through the value, and refuse replies that do not fit | Accepted | 2026-11-06 |
| [0025](0025-refuse-an-incomplete-tool-schema.md) | Refuse a tool whose input schema is incomplete or not an object | Accepted | 2026-11-11 |
| [0026](0026-build-a-tool-once-when-registering.md) | Build a tool once when registering it, and pass it on by reference | Accepted | 2026-11-11 |
| [0027](0027-report-why-a-tool-was-refused.md) | Report why a tool was refused, in a one-byte result | Accepted | 2026-11-11 |
| [0028](0028-esp-idf-port-takes-the-packet-limit-from-the-application.md) | Have the application give the ESP-IDF port the broker's packet limit | Accepted | 2026-11-12 |
| [0029](0029-connection-manager-sends-tracked-state-on-connect.md) | Send tracked subscriptions and retained publishes only from `on_connected()` | Accepted | 2026-11-12 |
| [0030](0030-retain-resources-and-prompts-documents.md) | Retain resources and prompts documents, and grant their list changes through them | Accepted | 2026-11-13 |
| [0031](0031-use-a-node-from-one-thread.md) | Register before the MQTT client starts, then use a node only from its message thread | Accepted | 2026-11-13 |
| [0032](0032-make-refusals-results-the-caller-must-read.md) | Return every refusal as a result the caller must read | Accepted | 2026-11-13 |
| [0033](0033-hand-work-to-the-message-thread-with-port-helpers.md) | Give each port a helper that keeps the node on one thread | Accepted | 2026-11-13 |
| [0034](0034-ship-a-static-library-with-its-configuration.md) | Ship a static library whose configuration travels with it | Accepted | 2026-11-14 |
| [0035](0035-keep-discovery-documents-until-cleared.md) | Keep discovery documents on the broker until they are replaced or cleared | Accepted | 2026-11-17 |
