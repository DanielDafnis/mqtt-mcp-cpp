# MCP over MQTT — Binding Specification

**Version:** 1.2.0 (versioned independently of the library; see
[ADR-0023](../adr/0023-publish-a-binding-specification.md)).
**Status:** Draft — complete through §10.

Revision history (every revision before 1.1.0 is editorial: no normative
requirement, item number or wire behavior changed from 1.0.0 to 1.0.5):

- **1.2.0 (2026-11-17)** — retained capability and catalogue documents no
  longer carry a message expiry (B5.10, B8.10). Under 1.1 a document
  expired `ttlMs` after it was published and nothing republished it, so a
  device's documents vanished from the broker about a minute after it
  connected. Adds B5.20, which says who may clear the documents of a
  device that is gone. A 1.1 reader sees no difference except that the
  documents are still there. See
  [ADR-0035](../adr/0035-keep-discovery-documents-until-cleared.md).
- **1.1.1 (2026-11-14)** — adds §5.3, numbered items B5.15 to B5.19 for
  the catalogue methods themselves (`tools/list`, `resources/list`,
  `resources/templates/list`, `resources/read`, `prompts/list`,
  `prompts/get`) as served over this binding. They state what the
  reference implementation already does, so no wire behavior changes. §10
  lists every item's test status.
- **1.1.0 (2026-11-13)** — adds two retained catalogue documents,
  `mcp/<device>/resources` and `mcp/<device>/prompts` (B5.14), and lets
  `subscriptions/listen` grant `resourcesListChanged` and
  `promptsListChanged` through them (B6.8). The change is additive: a 1.0
  reader that never subscribes to the new topics sees no difference, and a
  1.0 server still conforms by never granting either filter. B2.1, B2.2,
  B6.5, B6.7, B7.5 and B8.2 are updated to name the new documents. See
  [ADR-0030](../adr/0030-retain-resources-and-prompts-documents.md).
- **1.0.5 (2026-11-05)** — removes references to specific test files and
  test function names; §10 now lists each item's status only.
- **1.0.4 (2026-11-03)** — §8's informative note on the reference
  implementation's de-duplication defaults now gives its capacity in bytes
  (a 16 KB reply buffer, ADR-0012) instead of entries.
- **1.0.3 (2026-10-29)** — first version tracked in the public repository.
  Removes references to the project's internal planning notes, corrects
  informative statements that had gone stale (request ids are random, not
  a counter; §3.3's CONNACK gap is closed for the Paho port), and fixes the
  §10 item count.
- **1.0.2 (2026-10-28)** — the Paho port's header moved to
  `src/port/paho/include/mcp/port/paho.hpp`; references updated.
- **1.0.1 (2026-09-19)** — informative prose and cross-references updated
  after ADR-0007, ADR-0005 and `resources/*` + `prompts/*` (ADR-0016)
  landed in the reference implementation.

**Conformance numbering convention:** every normative requirement below
(each MUST/SHOULD/MAY) carries a bracketed item number, `[B<section>.<n>]`.
Each item number is meant to be cited by the conformance test that checks it
(§10 is the checklist), so a search for the item number finds its
assertion. An item with no matching test is not yet conformant, regardless
of what the implementation happens to do — §7's OPTIONAL,
deliberately-unimplemented items are the one documented exception (see
§10).

The key words **MUST**, **MUST NOT**, **REQUIRED**, **SHALL**, **SHALL
NOT**, **SHOULD**, **SHOULD NOT**, **RECOMMENDED**, **MAY**, and
**OPTIONAL** are to be interpreted as described in RFC 2119.

This document specifies how the Model Context Protocol (MCP), revision
2026-07-28, is carried over MQTT. It is normative for independent
implementations; the C++ library in this repository is one implementation
of it, not the other way around. Where the two disagree, one of them is a
bug — see the relevant ADR for which.

---

## §1. Connection establishment

**[B1.1]** An implementation MUST support MQTT 5.0 as its primary protocol
version. This binding's correlation, discovery, and message-expiry
features (§4, §5, §8) all depend on MQTT5 PUBLISH properties
(`response_topic`, `correlation_data`, `message_expiry_interval`, user
properties) that do not exist on the wire in MQTT 3.1.1.

**[B1.2]** An implementation MAY support MQTT 3.1.1 as a degraded fallback
mode. A node MUST detect which protocol version the broker's CONNACK
actually granted — `mqtt::create_options`/`connect()` requesting MQTT5 does
not guarantee the broker honored it — before selecting a correlation mode
(§4). The reference implementation's `paho::broker_supports_mqtt5()`
(`src/port/paho/include/mcp/port/paho.hpp`) is this check for the Paho C++ port;
any port MUST provide an equivalent. When MQTT5 is unavailable, a node
MUST construct its `RequestCorrelator` with `CorrelationMode::TopicPair`
(§4.2) rather than attempting to use response-topic/correlation-data
properties that will silently not be transmitted.

**[B1.3]** A node's `client_id` (the MQTT-protocol connection identifier,
distinct from the MCP-layer device id in §2 — an implementation MAY choose
to make them equal, but the two are conceptually separate: `client_id` is
never placed in a topic string or interpreted by any handler) SHOULD be
stable across reconnects when `clean_start=false` (§1.5) is used, since the
broker keys session state (subscriptions, in-flight QoS state) by
`client_id`.

**[B1.4] Clean start and session expiry.** This binding uses MQTT session
persistence for transport durability — subscription survival across a
reconnect — never for MCP protocol state, which the 2026-07-28 revision
does not have. `paho::ConnectSettings::clean_start` and
`session_expiry_interval` (`src/port/paho/include/mcp/port/paho.hpp`) are
transport-durability knobs configured on transport grounds only:

- A node whose subscriptions matter across a broker restart or network
  blip (any node using `subscriptions/listen`, §6, or expecting retained
  discovery documents to keep working after a reconnect) SHOULD set
  `clean_start=false` with a nonzero `session_expiry_interval`.
- `mcp::transport::ConnectionManager` (`include/mcp/transport/connection_manager.hpp`)
  replays every tracked subscription and connect-time publish on
  `on_connected()` regardless of whether the session actually persisted,
  so correctness does not depend on getting this choice right — only
  message-loss-during-the-gap does.

**[B1.5] Last Will and Testament (LWT) is REQUIRED.** Every node MUST
declare an LWT at connect time: topic `mcp/<device>/presence` (§2), empty
payload, `retain=true`, at the QoS the node publishes its online presence
document at (§5, RECOMMENDED QoS 1). This is this binding's replacement
for the `ping` keepalive that MCP 2026-07-28 removed
([ADR-0001](../adr/0001-target-mcp-2026-07-28-only.md)): an ungraceful disconnect (crash, power loss, network partition) causes the
broker to publish the will, which — because MQTT deletes a retained
message whose payload is empty — clears the device's presence registration
automatically, with no peer needing to detect a missing heartbeat. A
graceful shutdown SHOULD publish the same empty retained message
explicitly rather than relying on disconnecting to trigger the will.

**[B1.6]** Device ids used to construct any topic in §2 MUST satisfy the
grammar in that section before being used to build a `client_id`, a topic
segment, or an LWT topic.

**[B1.7] Maximum Packet Size advertisement.** When
connected over MQTT5 (§1.1), a node SHOULD set the CONNECT *Maximum
Packet Size* property (`paho::ConnectSettings::maximum_packet_size`,
`src/port/paho/include/mcp/port/paho.hpp`) to its own inbound payload ceiling plus
MQTT-framing margin. See §3.3 for the full normative treatment, including
why this is a SHOULD alongside a MUST local check, not a substitute for
one.

---

## §2. Addressing

Every topic string in this binding is built and parsed by exactly one
module in the reference implementation —
`mcp::transport::topic` (`include/mcp/transport/topic_scheme.hpp` +
`src/transport/topic_scheme.cpp`) — per
[ADR-0005](../adr/0005-topic-scheme-and-device-ids.md)'s mandatory
conversion seam. An independent implementation is not required to
structure its code this way, but MUST produce byte-identical topic strings
for the same inputs.

**[B2.1] Topic table.**

| Purpose | Topic | Notes |
| --- | --- | --- |
| Request (Mqtt5Properties mode) | `mcp/<device>/rpc/request` | `<device>` is the *target* (responder) |
| Request (TopicPair mode) | `mcp/<device>/rpc/request/<requester>` | `<requester>` is the sender's own device id |
| Response (Mqtt5Properties mode) | `mcp/<device>/rpc/response` | `<device>` is the *requester*; fixed, carried via the PUBLISH `response_topic` property |
| Response (TopicPair mode) | `mcp/<device>/rpc/response/<responder>` | `<responder>` is the sender's own device id |
| Presence | `mcp/<device>/presence` | retained; §1.5, §5 |
| Capability | `mcp/<device>/capability` | retained `server/discover` result; §5 |
| Tools | `mcp/<device>/tools` | retained `tools/list` result; §5 |
| Resources | `mcp/<device>/resources` | retained `resources/list` result; §5.2 (B5.14) |
| Prompts | `mcp/<device>/prompts` | retained `prompts/list` result; §5.2 (B5.14) |
| Resource delivery | `mcp/<device>/res/<resourceId>` | `subscriptions/listen`; §6 |

**[B2.2] Discovery filters.** `mcp/+/presence`, `mcp/+/capability`,
`mcp/+/tools` — a client subscribing to these three filters discovers every
peer and every peer's tools with zero requests sent. *(Added 1.1.0:)*
`mcp/+/resources` and `mcp/+/prompts` do the same for resource and prompt
catalogues.

**[B2.3] Device-identifier grammar.** A device id MUST match
`[A-Za-z0-9_-]{1,64}` — 1 to 64 characters, each an ASCII letter, digit,
underscore, or hyphen. This excludes every character MQTT gives
topic-structural meaning: `/` (level separator), `+` and `#` (wildcards),
and `$` (reserved-topic prefix, MQTT 5.0 §4.7.2), so a device id that
satisfies this grammar can never be mistaken for topic structure or
corrupt the topic it is placed into, regardless of where in the topic
string it appears. The reference implementation validates this grammar in
`mcp::transport::is_valid_device_id()`
(`include/mcp/transport/device_id.hpp`); every build function in
`mcp::transport::topic` takes a validated device id as a precondition and
does not re-validate it, while every parse function validates the
grammar on whatever it extracts from untrusted wire input.

**[B2.4] Wildcard handling.** A responder or requester MUST reject (treat
as foreign, not a match) any topic whose device-id-shaped segment fails
§2.3's grammar, including a segment that is itself a literal `+` or `#` —
those characters are meaningful only in a *subscription filter*, never in
a *published topic*, and a message actually published with one in a
device-id position is either a broker bug or a hostile publisher.

**[B2.5] `DeviceId` is a topic address, not an identity.** *(Cross-reference:
ADR-0005. The reference
implementation's `transport::DeviceId` is a validated type, separate from
`protocol::Implementation`.)* A device id
determines where a message is published and matched — nothing more. MCP's
own `Implementation{name, version}` (`clientInfo`/`serverInfo`, carried in
`_meta` per the stateless `_meta` model) is a **self-reported identity**
that this binding never uses for routing and that MUST NOT be treated as
authenticating anything (a deliberately stricter restatement of the base
spec's own SHOULD NOT here — see §9.5 for why). Two different peers MAY
report the same `Implementation`; the same device id MUST NOT be reused by
two peers connected concurrently, but nothing at the MQTT layer enforces
that — see §9 for what a deployment's authorization story must actually
rest on.

**[B2.6] Bounded topic length.** Every topic in
§2.1's table other than resource delivery is bounded by construction:
each `<device>`/`<requester>`/`<responder>` segment is already
grammar-bounded to 64 bytes by §2.3, so the fixed prefixes and suffixes
around them give a small, constant worst-case topic length. Resource
delivery is the one exception — `<resourceId>` is opaque to this binding
and not grammar-bounded the way a device id is — so an implementation
MUST bound the assembled `mcp/<device>/res/<resourceId>` topic (the
reference implementation's `MCP_MAX_TOPIC_LEN`, `include/mcp/config.hpp`,
default 256 bytes) and MUST reject construction of a topic that would
exceed it rather than truncating or allocating past the bound
(`mcp::transport::topic::resource()` returns `std::nullopt`).

---

## §3. Message framing

**[B3.1]** Every PUBLISH payload MUST contain exactly one JSON-RPC 2.0
message — a single `Request`, `Response`, or (per this binding's out-of-scope
list) notification — serialized as UTF-8 text. No batching: a client that
wants to send N requests publishes N times, one PUBLISH per message. This
mirrors this project's `jsonrpc::serialize()`/`jsonrpc::parse()`
(`include/mcp/jsonrpc/message.hpp`), which operate on one message per call
with no array-of-messages framing.

**[B3.2]** A PUBLISH payload MUST be valid UTF-8. An implementation
receiving a payload that fails to parse as UTF-8 or as JSON MUST NOT
attempt partial recovery; it MUST discard the message and, if it was
plausibly addressed to this device (§2.4), MAY log the failure. It MUST
NOT publish a JSON-RPC error response for a payload that could not even be
parsed as JSON-RPC, since there is no request id to correlate an error
response against.

**[B3.3] A bounded, locally-enforced payload ceiling.** An implementation MUST define a maximum inbound payload size
(`MCP_MAX_PAYLOAD_BYTES` in the reference implementation,
`include/mcp/config.hpp`, default 8192 bytes) and MUST reject a PUBLISH
whose payload exceeds it with a JSON-RPC `-32600` (`InvalidRequest`) error
response, **before** attempting to parse the payload as JSON at all — this
is a byte-length check ahead of the parser, not a parse failure
(`mcp::node::McpServer::handle_message()` is the reference implementation). This is on top of, not instead
of, §3.4's message-framing rule and §3.2's malformed-payload handling.

An implementation SHOULD also **advertise** this ceiling to the broker via
the MQTT5 CONNECT *Maximum Packet Size* property (MQTT 5.0 §3.1.2.11.4,
property identifier 39) when connected over MQTT5 — but this is a strictly
weaker, complementary mechanism, not a substitute for the local check
above, for a reason worth stating precisely: per **[MQTT-3.1.2-24]**
("The Server MUST NOT send packets exceeding Maximum Packet Size to the
Client") and **[MQTT-3.1.2-25]** ("Where a Packet is too large to send,
the Server MUST discard it without sending it and then behave as if it
had completed sending that Application Message"), a conformant broker
does **not** refuse an oversized PUBLISH from the *sender* — it accepts
that PUBLISH normally, and *silently* discards its own copy bound for a
receiver that advertised too small a ceiling. Neither party sees an
error: the sender's PUBLISH completes as if delivered, and the receiver
never sees the message at all, so a caller's pending request degrades to
a `LocalFailure::Timeout` (see
[ADR-0008](../adr/0008-local-failures-are-not-jsonrpc-errors.md)) rather
than the diagnosable `-32600` the local check above produces. This
degradation is the whole reason local enforcement is the primary, MUST
mechanism and the CONNECT advertisement is only a SHOULD: MQTT 3.1.1 has
no such property at all, and even on MQTT5 a broker may not honour it.

The property measures the **entire MQTT Control Packet** — fixed header +
variable header + payload, per MQTT 5.0 §2.1.4's definition of packet
size, not merely the JSON-RPC payload — so an implementation's advertised
value MUST include margin for the surrounding MQTT framing (topic name,
the `response_topic`/`correlation_data`/user-property MQTT5 properties,
the packet identifier at QoS > 0), sized from this binding's own topic
and property bounds rather than guessed: the reference implementation
uses `MCP_MAX_PAYLOAD_BYTES + 2 * MCP_MAX_TOPIC_LEN + 256`
(`mcp::port::paho::ConnectSettings::maximum_packet_size`), accounting for
a topic name and a `response_topic` property each up to
`MCP_MAX_TOPIC_LEN`. A value of exactly zero is a Protocol Error under
MQTT 5.0 §3.1.2.11.4 ("a value of zero"); an implementation MUST either
reject that configuration or, as the reference implementation does, treat
zero as "omit the property" — the spec's own meaning for an absent
Maximum Packet Size ("no limit... is imposed").

**The outbound direction:** MQTT 5.0 §3.2.2.3.6 defines the
mirror-image property in CONNACK — the *broker's own* advertised Maximum
Packet Size, which the client MUST NOT exceed when publishing
(**[MQTT-3.2.2-15]**), on pain of a Protocol-Error DISCONNECT (reason
code `0x95`, "Packet too large" — a connection-ending failure, not a
per-message one, per §4.13.1). A node that ignores this limit and has a
large `tools/call` result on a broker with a tight limit MAY have its whole
connection torn down rather than see one message rejected, so an
implementation SHOULD read the CONNACK property and refuse an oversized
publish locally. *(Informative:* the reference implementation's Paho port
does this — `transport::encoded_publish_size()` computes the exact MQTT 5
packet size, and `PahoTransport::set_broker_maximum_packet_size()`, fed from
CONNACK via `broker_maximum_packet_size()`, refuses an oversized publish;
verified byte-exact against Mosquitto's `max_packet_size`. The ESP-IDF port
enforces the same limit through `EspMqttTransport::set_broker_maximum_packet_size()`,
but the application must supply the value, because esp-mqtt does not expose
CONNACK's property.)*

**[B3.4]** A single JSON-RPC message MUST NOT span multiple PUBLISH
packets, and a PUBLISH packet's payload MUST NOT contain more than one
JSON-RPC message concatenated. MQTT provides no inter-packet framing a
receiver could use to reassemble a split message, so this is a hard
constraint, not a style preference.

---

## §4. Correlation

MQTT has no equivalent of CoAP's Token field — "which in-flight call does
this reply answer, and where do I even publish the reply" has to be
designed in rather than assumed. This binding defines two addressing
modes, chosen per node/link at connection time based on §1.2's MQTT5
availability check. `mcp::transport::RequestCorrelator`
(`include/mcp/transport/correlator.hpp`) is the reference implementation of
this section; `mcp::transport::topic` (§2) supplies every topic string it
uses.

**[B4.1] Mode selection.** A node MUST use `Mqtt5Properties` mode
(§4.2) when connected over MQTT5 (§1.1), and MUST fall back to
`TopicPair` mode (§4.3) when connected over MQTT 3.1.1 or when MQTT5
PUBLISH properties are otherwise unavailable on the connection (§1.2). A
node MUST NOT mix modes on a single connection — the mode is a property of
the connection, decided once, before any request is sent.

**[B4.2] Mqtt5Properties mode.** The requester publishes its request to
the target's fixed request topic (`mcp/<target>/rpc/request`, §2.1),
setting two MQTT5 PUBLISH properties:

- `response_topic` = the requester's own fixed reply topic,
  `mcp/<requester>/rpc/response`.
- `correlation_data` = the JSON-RPC request `id`, serialized (the
  reference implementation uses `jsonrpc::id_to_string()`).

A responder MUST copy both properties unchanged onto its reply PUBLISH:
publish the response payload to the `response_topic` it received, with
`correlation_data` set to exactly what arrived on the request (byte-for-byte,
not merely "the same request id" — a requester MAY use `correlation_data`
as an opaque token rather than deriving it from the JSON-RPC id, though
this binding's own requester always derives it that way). Every reply for
a device, from every peer, lands on the one topic
`mcp/<device>/rpc/response` — the requester distinguishes which pending
call a given reply answers purely by the JSON-RPC response `id` embedded
in the payload, not by anything at the MQTT layer.

**[B4.3] TopicPair mode.** No MQTT5 properties are used. The requester's
own device id is appended as a trailing topic segment on the request:
`mcp/<target>/rpc/request/<requester>` (§2.1). A responder subscribed to
`mcp/<self>/rpc/request/+` reads the trailing segment back off the topic
the request arrived on (`topic::requester_from_request()`, §2) and
replies to `mcp/<requester>/rpc/response/<self>`. The requester subscribes
to `mcp/<self>/rpc/response/+` to catch replies from any peer.

**[B4.4] Choosing which mode a responder answers in.** A responder MUST
determine the correlation mode of an inbound request from the request
itself, not from its own connection state alone (a broker bridging MQTT5
and 3.1.1 clients, or a client library that silently downgrades, makes
"my own connection is MQTT5" an unsafe assumption about the peer): if the
inbound PUBLISH carries a `response_topic` property, the responder MUST
treat it as Mqtt5Properties mode and reply per §4.2, regardless of the
responder's own negotiated protocol version. Otherwise it MUST treat the
message as TopicPair mode and reply per §4.3. `reply_target()`
(`include/mcp/transport/correlator.hpp`) implements exactly this dispatch.

**[B4.5] Malformed correlation state.** A responder receiving a request
whose topic does not match either §4.2's or §4.3's shape for a device this
node owns (per §2.4) MUST NOT attempt to reply — there is no topic to
reply to that this binding defines — and MUST discard the message. A
requester receiving a reply whose `correlation_data` (§4.2) or response
`id` (both modes) does not match any pending request MUST discard it
without error; this is expected and unremarkable under §8's at-least-once
delivery, not a fault condition to surface.

---

## §5. Discovery and presence

### §5.1 Presence

A device's presence document is what lets a mesh peer discover it and its
capability and catalogue topics (§5.2) with zero requests sent.
`mcp::protocol::PeerPresence`
(`include/mcp/protocol/presence.hpp`) and `mcp::node::presence_online()`/
`presence_offline()` (`include/mcp/node/presence.hpp`) are the reference
implementation.

**[B5.1] Document shape.** A presence document, published as the JSON
payload of `mcp/<device>/presence` (§2.1), MUST be an object carrying
exactly these fields:

```json
{
  "deviceId": "sensor7",
  "componentType": "server",
  "implementation": { "name": "echo-server", "version": "0.1.0" },
  "protocolVersion": "2026-07-28",
  "capabilityTopic": "mcp/sensor7/capability"
}
```

`deviceId` MUST be a string (not necessarily validated against §2.3's
grammar by a *reader* — see B5.4 below on why this project does not bother).
`componentType` MUST be exactly `"server"` or `"client"`. `implementation`
MUST be a valid MCP `Implementation` object (`name` and `version` required,
same shape as `clientInfo`/`serverInfo`). `protocolVersion` MUST be a
string; a reader MUST NOT reject a presence document merely because its
`protocolVersion` differs from its own (the document is still informative —
"something is there" — even from a peer running a different revision).
`capabilityTopic` MUST be a string naming where that device's retained
`server/discover` result can be found (§5.2), even before that topic has
ever been published to.

**[B5.2] Publishing.** A node offering presence MUST publish its document
retained (§1's retained-message discovery pattern), at QoS 1, to
`mcp/<device>/presence`, and MUST set the MQTT5 user property
`mcp-component-type` (key exactly that string) to the same value as the
document's own `componentType` field — borrowed from EMQX's convention
(ADR-0005) so a subscriber can filter by role without parsing every
payload.

**[B5.3] Self-observation.** The discovery filter `mcp/+/presence` (§2.2)
matches a device's own presence topic along with every peer's. An
implementation MUST NOT rely on a subscriber never observing its own
document — this is not a fault condition, and a reader that cares about
excluding itself MUST do so by comparing against its own device id, not by
assuming the transport filters it out.

**[B5.4] Presence is self-reported, like everything else in §2.5.** A
reader MUST NOT use a presence document's `deviceId` for anything the
topic it arrived on doesn't already establish, and MUST NOT treat presence
(the document existing at all) as authenticating the peer's identity or
authorizing anything — see §2.5 and §9 for the actual trust
model. A mismatch between a document's self-reported `deviceId` and the
device segment of the topic it was retained/delivered on is not defined as
an error condition by this binding; a reader MAY ignore it or flag it, but
MUST NOT crash or corrupt other state over it.

**[B5.5] Offline / clearing (LWT).** Per §1.5, a device's Last Will and
Testament MUST be an empty-payload, retained publish to its own
`mcp/<device>/presence` topic. A graceful shutdown SHOULD publish the same
empty retained message explicitly rather than relying solely on the
will. Since MQTT deletes a retained message whose payload is empty, both
paths converge on the same broker-side effect: the device's presence entry
disappears from retained storage, and a live subscriber receives an
empty-payload delivery on that topic as the "this device just went
offline" signal. A reader MAY treat an empty payload on this topic
specially (e.g. surface an explicit offline notification); this binding
does not require it to, and the reference implementation
(`mcp::node::McpNode::route()`) does not — it recognizes the topic shape
but reports nothing to the application for an empty or otherwise
unparseable payload, relying on retained-storage absence for any later
subscriber instead of a synthesized negative event.

**[B5.6] Reconnection.** MQTT retained messages live at the broker, not
the publisher's connection, so a device's own reconnect does not by itself
require republishing its presence document — the broker still has it,
unless the broker itself lost retained state (e.g. a restart with no
persistence). Since MQTT gives a client no signal distinguishing "the
broker kept everything" from "the broker just came up empty," a node MUST
republish its presence document on every reconnect, unconditionally — this
is a harmless no-op when the broker already had it, and correct recovery
when it didn't. The reference implementation gets this for free from
`mcp::transport::ConnectionManager`'s connect-publish replay (any
`retain=true` publish is automatically tracked and reissued by
`on_connected()`), so `mcp::node::McpNode` itself contains no
reconnect-specific presence logic at all — but this requirement binds any
implementation, however it chooses to satisfy it.

### §5.2 Capability and catalogue documents

A device's presence document (§5.1) names where its retained capability
document can be found (`capabilityTopic`); this section defines what lives
there, and at the companion tools topic. Together they let a peer joining
the mesh late discover every device's capabilities and full tool catalogue
with zero requests sent.
`mcp::node::capability_document()`/`tools_document()`
(`include/mcp/node/capability.hpp`) are the reference implementation.

**[B5.7] Two documents, not one.** A server MUST publish its
`server/discover` result retained on `mcp/<device>/capability` (§2.1), and,
if and only if it has installed at least one tool, its `tools/list` result
retained on `mcp/<device>/tools` (§2.1). A device offering no tools MUST
NOT publish anything (retained or otherwise) to `mcp/<device>/tools` — the
absence of a retained message on that topic, not an empty `tools` array
retained there, is how a reader distinguishes "no tools" from "hasn't
published yet."

**[B5.8] Byte-identical to the live result.** The payload of
`mcp/<device>/capability` MUST be the exact same bytes a live
`server/discover` request answered at the same moment would return as its
`result` — not the full JSON-RPC response envelope (there is no request id
to wrap; see §5.9), just the `Result` object itself: `supportedVersions`,
`capabilities`, optional `instructions`, the required `ttlMs`/`cacheScope`
(§5.10), and `resultType`/`_meta["io.modelcontextprotocol/serverInfo"]` (the same stamping every live
response gets — see [ADR-0011](../adr/0011-validate-meta-before-dispatch.md)).
The same rule applies to `mcp/<device>/tools` against a live `tools/list`
request carrying no `cursor`. This is what makes the retained documents a
substitute for the live call rather than a second, potentially-diverging
source of truth; the reference implementation enforces it structurally by
building both from the same underlying functions the live handlers use
(`protocol::build_discover_result()`/`ToolRegistry::build_list_result()`)
rather than maintaining separate logic.

**[B5.9] No JSON-RPC envelope.** Unlike every other payload in this binding
(§3.1: "exactly one JSON-RPC 2.0 message"), a retained discovery document is
the bare `Result` object, not a `Request`/`Response`/`Notification`
envelope — there is no request this is a reply to, so there is no `id` to
carry and no `jsonrpc: "2.0"` field to add. A reader MUST parse
`mcp/<device>/capability` and `mcp/<device>/tools` payloads as a bare
CacheableResult object, not as a JSON-RPC message.

**[B5.10] A retained document carries no message expiry** *(changed
1.2.0)*. A capability or catalogue document MUST be published without the
MQTT5 `message-expiry-interval` property, so the broker keeps it until its
device replaces it (B5.12, B5.13) or it is cleared (B5.11, B5.20). The
`ttlMs` field stays in the document, because the document is the same
CacheableResult a live request returns, but for a retained document it is
only a hint to a reader that is *not* subscribed to the topic: how long it
may reuse the copy it read. A subscribed reader needs no hint, since the
broker delivers every new version. Before 1.2.0 this item set the expiry
to `ttlMs`. Nothing republished the document before it expired, so a
device's documents disappeared about a minute after it connected, and a
peer arriving later found its presence but none of its catalogues.
Whether the device is alive is presence's job (§5.1, kept current by the
Last Will), not the catalogue's. The reference implementation is
`mcp::node::retained_result_publish()` (`src/node/capability.cpp`).

**[B5.11] `cacheScope: "private"` MUST suppress retention.** A retained
MQTT message is readable by any future subscriber, with no per-subscriber
access control at the MQTT layer (see §9 for what a broker ACL
can and cannot provide here) — so a `Private`-scoped result MUST NOT be
placed in retained storage. An implementation publishing a private-scoped
capability or tools result MUST instead publish an empty payload, still
`retain=true`, to the same topic: this clears any document previously
retained there (§1.5's same empty-retained-payload convention) rather than
silently leaving stale public content behind. `mcp::node::retained_result_publish()`
implements this rule in one place for both documents. This project's own
server/discover and tools/list handlers always answer `CacheScope::Public`
(capabilities and the tool catalogue never vary per caller), so this rule
is not reachable through this project's own traffic today — it binds any
implementation that does vary its result by caller.

**[B5.12] Reconnection.** Same rule as §5.6 for presence: since MQTT gives
a client no signal distinguishing "the broker kept retained storage" from
"the broker just came up empty," a node MUST republish its capability
document, and its tools document if it has one, on every reconnect,
unconditionally. The reference implementation gets this for free the same
way presence does — any `retain=true` publish passing through
`mcp::transport::ConnectionManager` is automatically tracked and replayed
by `on_connected()` — so `mcp::node::McpNode::publish_capabilities()`
contains no reconnect-specific logic of its own either.

**[B5.13] Republish on change.** A server MUST republish its capability
document whenever its declared capabilities change, and its tools document
whenever its tool catalogue changes (a tool added, removed, or its schema
changed) — a stale retained document is worse than no document, since a
reader has no way to know it is stale and nothing expires it (B5.10). The
reference implementation makes this an explicit, idempotent, re-callable
operation (`McpNode::publish_capabilities()`) rather than something
triggered automatically by every mutation, since it has no observer on
`ServerCapabilities`/`ToolRegistry` mutation to hook.

**[B5.14] Resources and prompts documents** *(added 1.1.0)*. A server MUST
publish its `resources/list` result retained on `mcp/<device>/resources`
if it declares the `resources` capability with `listChanged: true`, and
its `prompts/list` result retained on `mcp/<device>/prompts` if it
declares the `prompts` capability with `listChanged: true`. A server MAY
publish these documents without declaring `listChanged`, but MUST NOT
publish either document for a capability it does not declare. Unlike
B5.7's tools rule, an empty list is published rather than omitted: the
capability declaration, which the capability document already carries,
is what tells a reader whether the catalogue exists. B5.8 through B5.13
apply to both documents exactly as they apply to the tools document, with
`resources/list` and `prompts/list` in place of `tools/list`. The
`resources/list` document carries resources only, not resource templates.
A reader that also tracks `resources/templates/list` SHOULD fetch it
again whenever a new resources document arrives, since B5.13's republish
of the catalogue covers the templates list too. The reference
implementation is `mcp::node::resources_document()`/`prompts_document()`,
published by `McpNode::publish_capabilities()`.

**[B5.20] Clearing the documents of a device that is gone** *(added
1.2.0)*. Since B5.10 lets a document outlive its device, a deployment MAY
run a cleaner: a client with publish rights on the discovery topics that
clears them (§1.5's empty retained payload) for devices that are gone.
A cleaner:

- MUST treat a device as online exactly while a non-empty presence
  document is retained for it, and MUST NOT clear any document of an
  online device.
- MUST NOT clear a device's documents until the device has been offline
  for a grace period the deployment chooses. A device that sleeps between
  reports is offline most of the time, and its catalogue is still what a
  peer needs in order to call it when it wakes.
- MUST stop counting when the device's presence returns.
- MAY, when it shuts down cleanly, clear the documents of every device
  that is offline at that moment, whatever the grace period.
- MUST clear only the capability and catalogue topics (`capability`,
  `tools`, `resources`, `prompts`). Presence is cleared by the device or
  its Last Will.

Clearing is always recoverable, because a device republishes all of its
documents when it reconnects (B5.12). One race remains: a cleaner that
decides to clear at the instant a device reconnects can publish its clear
after the device's new documents. The window is the cleaner's own latency
to the broker, and the device's next reconnect or catalogue change repairs
it. The reference implementation is `examples/mesh_janitor`.

### §5.3 Catalogue methods

The documents in §5.2 are the retained form of the catalogue methods. This
section states what the live methods must do over this binding, so that
the two forms cannot drift apart. Each method is answered as an ordinary
request (§4), and its reply is one message (§3).

**[B5.15] Lists are not paginated.** `tools/list`, `resources/list`,
`resources/templates/list` and `prompts/list` MUST return the whole list
in one result, with no `nextCursor`. A retained document (§5.2) is one
payload, so a list too long for one payload cannot be retained either. A
request that carries a non-empty `cursor` MUST be answered with `-32602`
(`InvalidParams`), since this server never issued one.

**[B5.16] List results are cacheable and public.** Each of the four list
results MUST carry `ttlMs` and `cacheScope: "public"`. They are the same
for every caller, which is what lets them be retained (B5.11).

**[B5.17] Unknown names are invalid parameters.** `tools/call` naming a
tool, `resources/read` naming a URI and `prompts/get` naming a prompt
that this server does not serve MUST be answered with `-32602`, not
`-32601`: the method exists, its argument does not. A missing or
non-string `uri` or `name` gets the same code.

**[B5.18] `resources/read` is cacheable; `prompts/get` is not.** A
`resources/read` result MUST carry `ttlMs` and `cacheScope`, from the
handler if it sets one and otherwise from the server's default. A
`prompts/get` result MUST NOT carry them: a prompt is built from the
caller's arguments.

**[B5.19] A result that does not fit is refused whole.** A catalogue
method whose result would exceed the payload ceiling (B3.3), or a
server-side bound such as the number of resource contents or prompt
messages, MUST be answered with `-32603` (`InternalError`) rather than a
truncated result. The reference implementation also refuses, when the
registry is installed or republished, a list that does not fit (see
ADR-0032).

## §6. `subscriptions/listen` mapping

**[B6.1] This binding does not simulate a held-open stream.** MCP
2026-07-28's `subscriptions/listen` (schema:
`SubscriptionsListenRequestParams`/`SubscriptionsListenResult`) models
delivery as an open response stream on the connection the request arrived
on — a `notifications/subscriptions/acknowledged` message, then zero or
more `notifications/resources/updated` messages, then an optional terminal
completion result, all correlated by the request's own JSON-RPC id. MQTT
has no equivalent of a held-open request/response pair: every PUBLISH is a
discrete, independent message, and this binding's correlation model (§4)
matches exactly one reply to exactly one request. An implementation MUST
NOT attempt to keep a `subscriptions/listen` request "open" across multiple
PUBLISHes — see ADR-0015
for the full reasoning behind the mapping in B6.2–B6.6 below.

**This is a disclosed, deliberate non-conformance with two spec
requirements, not merely an adaptation of transport mechanics.** The base
spec states plainly: *"The server MUST send `notifications/subscriptions/acknowledged`
as the first message carrying the subscription's ID in `_meta` … and MUST
NOT send any notification on the subscription before it."* An
implementation of this binding never sends that message — there is no
stream for it to be "first" on. Separately, a server that grants
`toolsListChanged` under this binding never emits the spec's own
`notifications/tools/list_changed` message either (B6.4). An independent
implementer building a spec-literal MCP client against this binding MUST
be aware it will never observe either message, and must instead treat the
mechanisms B6.2–B6.6 define as this binding's complete substitute for both.

**[B6.2] `subscriptions/listen` is answered as an ordinary, single
request/response**, over the same topics and correlation convention (§4)
as any other method. The result MUST carry the spec-required
`_meta["io.modelcontextprotocol/subscriptionId"]`, set to the value of the
request's own JSON-RPC `id` — this is the entire correlation identity the
spec defines for a subscription, and this binding preserves it even though
it does not use it for stream correlation the way the spec's model does.

**[B6.3] The result additionally carries a `notifications` field, echoing
exactly which of the requested `SubscriptionFilter` types this server
actually grants.** Both the field's name and its meaning ARE spec-defined
— the base spec's own acknowledgment notification carries a `notifications`
field with the identical meaning: *"The `notifications` field in the
acknowledgment reflects the subset the server agreed to honor."* What is
binding-specific is only its *relocation*: onto the `subscriptions/listen`
result itself, rather than a separate `notifications/subscriptions/acknowledged`
message (B6.1) — legal per the base spec's *"The `result` MAY follow any
JSON object structure."* One representational difference an implementer
should know: the spec's acknowledgment OMITS unsupported filter types
rather than echoing them as `false`; this binding's `notifications` field
instead always echoes all four `SubscriptionFilter` fields explicitly
(`false`/empty for anything not granted), so a client here can rely on
every field always being present rather than needing to treat absence as
"not granted."

**[B6.4] `toolsListChanged` is granted if and only if it was requested AND
the responding server currently declares `tools.listChanged: true` in its
`ServerCapabilities` (ADR-0011's centrally-stamped capabilities) — merely
declaring `tools: {}` grants nothing.** This mirrors the spec's own
`server/tools` page: *"`listChanged` indicates whether the server will
emit notifications when the list of available tools changes"* — a server
that hasn't set that field is making no promise about list-changed
notifications at all, and this binding MUST NOT grant the filter on its
behalf. A server implementing this binding that wants to grant
`toolsListChanged` MUST therefore declare `tools.listChanged: true`
truthfully — which for this binding means delivering the equivalent of
that notification via *some* real mechanism, even though it is never the
spec's own `notifications/tools/list_changed` message (B6.1). The
reference implementation's mechanism: a client that receives
`toolsListChanged: true` in the result's `notifications` field MUST watch
for tool-catalogue changes by subscribing directly to that device's
retained tools topic, `mcp/<device>/tools` (§5.7) — no further
protocol-level action is required or defined. This works because
`mcp/<device>/tools` is already republished on every catalogue change
(§5.13) and is a fixed, deterministic function of the device id alone
(§2.1) — a client that already knows which device it called already knows
this topic, with nothing further to be told. B6.8 applies the same rule to
resources and prompts.

**[B6.5] `promptsListChanged`, `resourcesListChanged`, and every entry in
`resourceSubscriptions` MUST NOT be granted by an implementation of this
binding that does not itself implement a prompts or resources capability.**
*(Informative, updated 1.1.0:)* Having the capability is necessary but
not sufficient. A grant promises a notification, and this binding delivers
list-change notifications only through a retained document that is
republished on change. Before 1.1.0 no retained `resources` or `prompts`
document existed, so the reference implementation granted neither filter.
B5.14 now defines both documents, and B6.8 says when the two list-change
filters are granted. `resourceSubscriptions` is still never granted by the
reference implementation: per-resource update delivery (B6.6) is not
implemented, so `resources.subscribe` stays `false`. B6.5's normative
wording does not change: it forbids granting without the capability, and
it does not require granting with it. This is not a protocol error:
per the base spec, *"the server MUST NOT send notification types the
client has not explicitly requested,"* which does not obligate a server to
grant everything it is asked for. A client SHOULD treat an ungranted
filter as "not currently available from this peer," not as a fault.

**[B6.6] Resource-update delivery, when a future implementation of this
binding does support resources, MUST use the reserved topic
`mcp/<device>/res/<resourceId>` (§2.1) with a `notifications/resources/updated`-
shaped JSON-RPC Notification as the payload (`uri` in its params, echoing
the resource's own URI) — never a request-scoped delivery address, since
an MQTT topic has no single owning subscriber to scope one to.** No
`_meta["io.modelcontextprotocol/subscriptionId"]` is set on this
notification (unlike a spec-modeled stream message) for the same reason:
it is not scoped to any one subscription — the schema itself marks this
key optional on a `Notification`'s `_meta` specifically for this case (*"absent
on notifications not delivered via a subscription stream"*). `mcp::node::resource_update_notification()`
(`include/mcp/node/subscriptions.hpp`) is the reference primitive for this.
Nothing in this project's own traffic calls it, even now that
`resources/*` exists (1.0.1): `resourceSubscriptions` is never granted
(B6.5), so there is no subscriber to deliver to.

**[B6.7]** No client capability gates `subscriptions/listen` itself — any
peer MAY call it. A server capability (`tools.listChanged`, per B6.4, or
`resources.listChanged`/`prompts.listChanged`, per B6.8) only
gates whether a *specific requested filter* is granted, never whether the
method call itself succeeds; a request naming filters this implementation
never grants MUST still receive a normal, successful result (with those
fields false/empty in the `notifications` echo), never a JSON-RPC error.

**[B6.8] `resourcesListChanged` and `promptsListChanged` are granted if and
only if they were requested AND the responding server currently declares
`resources.listChanged: true` or `prompts.listChanged: true`
respectively** *(added 1.1.0)*. As in B6.4, declaring `resources: {}` or
`prompts: {}` alone grants nothing. A server that declares either
`listChanged: true` MUST publish and maintain the matching retained
document (B5.14), since that document is how the promise is kept. A client
that receives `resourcesListChanged: true` watches
`mcp/<device>/resources`, and one that receives `promptsListChanged: true`
watches `mcp/<device>/prompts`. No further protocol-level action is
defined, and neither `notifications/resources/list_changed` nor
`notifications/prompts/list_changed` is ever sent (B6.1).

## §7. Cancellation

Specified here so an independent implementation has a normative mapping to
build against, but **not implemented** by this project's own reference
code — [AGENTS.md](../../AGENTS.md)'s out-of-scope list records this
explicitly. Every item in this section is marked **OPTIONAL**: an
implementation of this binding MAY support cancellation, and none of the
conformance items below block claiming conformance with the rest of this
document. Two places in this section deliberately state a *different*
strength than the base spec's own wording — B7.4 and B7.6 say so
explicitly, rather than silently matching or diverging.

**[B7.1] (OPTIONAL) Mapping.** `notifications/cancelled`
(`{"requestId": <the target request's JSON-RPC id>, "reason"?: <string>}`,
per the base spec's cancellation pattern) MUST be published as an ordinary
JSON-RPC Notification (§3.1) to the same topic the *original* request was
published to — the target device's request topic (§2.1: `mcp/<device>/rpc/request`
in `Mqtt5Properties` mode, `mcp/<device>/rpc/request/<requester>` in
`TopicPair` mode). This requires no new topic: a `Notification`-shaped
message on a device's own request topic is already a defined, distinct
case in this binding's message-kind handling (§3, `jsonrpc::MessageKind::Notification`)
— it is dispatched and never answered, exactly matching cancellation's
fire-and-forget semantics (no response is ever expected or sent for a
`notifications/cancelled` message itself). A sender MUST only publish
`notifications/cancelled` referencing a request it itself previously
issued and still believes to be in progress — this is a sender-side
obligation from the base spec's own cancellation pattern (Behavior
Requirement 1), not merely a recipient-side courtesy.

**[B7.2] (OPTIONAL) Which side sends it.** Per the base spec's transport-
specific guidance, MQTT has no per-request held-open stream to close (§6/B6.1)
— the closest of the spec's two documented models (Streamable HTTP's
"close the stream" vs. stdio's "send `notifications/cancelled`") is
therefore stdio's: an implementation supporting cancellation MUST use an
explicit `notifications/cancelled` message rather than any transport-level
signal, since MQTT provides no equivalent of closing an HTTP stream.

**[B7.3] (OPTIONAL) A responder tearing down a `subscriptions/listen`
"stream" MUST send `notifications/cancelled` referencing that request's
id, and MUST NOT send `notifications/cancelled` for any other purpose —
this is a direct, unweakened restatement of the base spec's own server-side
requirement.** Under this binding specifically (§6.1, ADR-0015), a server
never holds a `subscriptions/listen` stream open in the first place, so
there is nothing for this requirement to ever trigger against — it applies
in full to any future implementation of this binding that DOES hold one
open (e.g. layering the spec's literal stream model on top, which ADR-0015
rejected for this project's own reference implementation, but which this
binding does not forbid an independent implementer from choosing instead).

**[B7.4] (OPTIONAL) Recipient behavior.** A recipient of `notifications/cancelled`
SHOULD stop processing the referenced request and free any resources
associated with it. **This binding intentionally states a stricter
requirement than the base spec here**: it says a recipient MUST NOT
publish a response for the cancelled request after cancellation is acted
on, where the base spec itself only says a recipient SHOULD not send one
(Behavior Requirement 3). A recipient MAY ignore a cancellation
referencing a request it does not recognize, has already completed, or
considers uncancellable — none of these are error conditions, and none
produce a reply (a `Notification` never gets one, per §3.1/B3.1
regardless). Both sides MUST tolerate the inherent race between a
cancellation and an in-flight reply crossing on the wire — e.g. a response
published concurrently with (or just before) a matching
`notifications/cancelled`; neither side is required to detect or resolve
this deterministically, and a requester SHOULD ignore any response to the
cancelled request that arrives afterward, matching the base spec's own
wording (Behavior Requirement 5) at its own strength.

**[B7.5] `subscriptions/listen` (§6) does not need cancellation semantics
under this binding, by construction.** The spec's cancellation pattern
exists partly to let a client tear down a held-open `subscriptions/listen`
stream; this binding has no held-open stream to tear down at all (§6.1,
ADR-0015)
— a client that wants to stop receiving catalogue-change notifications
(B6.4, B6.8) simply issues an ordinary MQTT `UNSUBSCRIBE` from
`mcp/<device>/tools` (or `resources`, or `prompts`), which requires no JSON-RPC message, no correlation
id, and nothing this section defines. B7.1–B7.4 remain available for a
genuinely long-running request this project doesn't have one of today
(every method this reference implementation registers — `server/discover`,
`subscriptions/listen`, `tools/*`, and the optional `resources/*` and
`prompts/*` — answers synchronously within one request/response pair).

**[B7.6] This entire section is a downgrade of a base-spec SHOULD to
OPTIONAL, stated here rather than left implicit.** The base spec's own
timeout guidance says an implementation *SHOULD* establish timeouts for
sent requests and, on expiry, *SHOULD* cancel by sending
`notifications/cancelled` on a transport with no stream to close (which
MQTT is, per B7.2). This binding does not require that: a requester on
this binding already gets an equivalent, load-bearing guarantee through
two independent mechanisms this document already specifies at MUST/SHOULD
strength — the requester's own local correlator timeout (`LocalFailure::Timeout`,
unaffected by whether a cancellation notification was ever sent) and
message expiry (§8.8, which bounds how long a *responder* can act on a
stale request even with no cancellation at all). Cancellation's practical
value under this binding is therefore narrower than under a
stream-oriented transport — freeing a responder's in-progress work
earlier, not correctness — which is why this document marks it OPTIONAL
rather than carrying the spec's SHOULD forward unweakened.

## §8. QoS and delivery

### §8.1 QoS per message class

**[B8.1]** A request PUBLISH (§4) and a response PUBLISH (§4) MUST use QoS
1 (at-least-once). QoS 0 (at-most-once) MUST NOT be used for either: a
silently dropped request or reply is indistinguishable from an unreachable
peer to the requester (`LocalFailure::Timeout`, [ADR-0008](../adr/0008-local-failures-are-not-jsonrpc-errors.md)),
which defeats the purpose of a request/response protocol built on top of
pub/sub. QoS 2 (exactly-once) MAY be used by an implementation that wants
the broker-level delivery guarantee it provides, but this binding does not
require it — §8.2/§8.3 below already define what an implementation must do
about duplicate delivery at QoS 1, which makes QoS 2's stronger broker-side
guarantee a performance/complexity trade an implementation is free to make
either way, not a correctness requirement.

**[B8.2]** A retained presence, capability or catalogue document PUBLISH (§5) MUST
use at least QoS 1 for the same reason as B8.1 — a peer's zero-RTT discovery
depends on the retained message having actually reached the broker's
retained-message store. Retained-message *delivery* to a subscriber, unlike
a live request/response, is not itself subject to redelivery races the way
§8.2 below describes: a subscriber either receives the current retained
message on `SUBSCRIBE` or it doesn't yet exist, with no duplicate-delivery
window to reason about.

### §8.2 At-least-once duplicate delivery and its implication for `tools/call`

**[B8.3]** QoS 1's at-least-once guarantee means a requester or responder
MUST expect to see the same PUBLISH delivered more than once on occasion —
this is normal MQTT behavior (a client reconnecting with a persistent
session and unacknowledged in-flight QoS1 publishes redelivers them with
`DUP=1`, per MQTT 5.0 §3.3.1.1), not a fault condition.

**[B8.4]** A `tools/call` handler that has an observable side effect
(actuating hardware, mutating external state, sending a message elsewhere)
MUST NOT assume QoS 1 alone makes it safe to invoke twice for what is
logically one request. §8.3 below is the mechanism this binding specifies
for a responder to protect itself from *inbound* redelivery reaching the
handler twice; it says nothing about a *requester* that, on its own
initiative, republishes the same logical call as a fresh request (a new
JSON-RPC id) after a timeout — from a responder's perspective that is
genuinely indistinguishable from two separate calls, and no amount of
transport-level de-duplication can or should paper over an application
retrying a non-idempotent action on its own.

### §8.3 The idempotent-receiver guarantee

**[B8.5]** A responder MUST de-duplicate inbound requests keyed on the pair
`(requester_device_id, id)` — the requester's device id (§4.2's
`response_topic`, or §4.3's requester topic segment) together with the
JSON-RPC request `id` — so that a redelivered PUBLISH carrying an
already-answered `(requester_device_id, id)` pair is answered with the
*same* reply the original delivery produced, without invoking the method
handler a second time. `id` alone MUST NOT be used as the key: distinct
requesters mint their own ids independently (this project's own
`RequestCorrelator` draws them at random, per ADR-0007, but other
implementations commonly count from 1), so two different peers' calls that
happen to carry the same `id` MUST NOT be treated as the same request. ADR-0012
is the normative record of this decision;
`mcp::transport::DedupWindow` (`include/mcp/transport/dedup_window.hpp`) is
the reference implementation, consulted by
`mcp::node::McpServer::handle_message()` between `_meta` validation
([ADR-0011](../adr/0011-validate-meta-before-dispatch.md))
and dispatch.

**[B8.6] The guarantee is bounded, not absolute, and MUST be documented as
such by any implementation, not silently overclaimed.** A de-duplication
window MUST be finite — a fixed capacity, with the oldest entry evicted on
overflow — and entries MUST expire after a bounded time-to-live. A
duplicate that arrives after its original entry has been evicted for
capacity or has expired for age MUST be treated as a fresh request and
re-executed; this is the accepted, documented limit of the guarantee, not a
defect. This bound exists because the alternative — an unbounded per-peer
table — is exactly the "map keyed by peer identity" that MCP 2026-07-28's
stateless server role forbids: a
responder's steady-state memory MUST NOT grow without limit as a function
of how many distinct requesters or requests it has ever seen, including
under a hostile or merely very active peer. The reference implementation's
defaults (replies kept in a 16 KB buffer, oldest dropped first, with a 30
second TTL; see [ADR-0012](../adr/0012-bounded-reply-cache-for-redeliveries.md))
are a starting point tunable per deployment, not a value this binding
mandates.

**[B8.7]** A responder that cannot determine a request's
`requester_device_id` from the message itself (§2's device-id extraction
failing for either correlation mode) MUST fail open — execute the request
normally, without attempting de-duplication — rather than fail closed by
refusing to answer. A missed de-duplication opportunity produces, at worst,
a duplicate execution of the request (the pre-existing at-least-once
behavior this section exists to reduce, not eliminate); refusing to answer
a well-formed request because its de-duplication key could not be computed
would make a purely internal bookkeeping failure visible as a protocol-level
outage, which is a strictly worse outcome.

### §8.4 Message expiry

**[B8.8]** A requester SHOULD set the MQTT5 `message_expiry_interval`
PUBLISH property (ADR-0006) on every request PUBLISH, derived from that
call's own response-timeout — the reference implementation
(`mcp::node::McpClient::call()`) sets it to the timeout rounded UP to the
nearest whole second, the property's own granularity, so a sub-second
timeout still yields a nonzero expiry rather than one a broker would treat
as already elapsed. This bounds how
long a broker may hold a queued PUBLISH for a currently-offline responder
before discarding it, per MQTT 5.0 §3.3.2.3.3: once a message's expiry
interval has passed with no successful onward delivery to a matching
subscriber, the broker MUST delete that queued copy rather than deliver it
late.

**[B8.9]** An implementation MUST NOT rely on message expiry alone as its
sole guard against late execution — it is enforced by the broker, is only
observable when a responder uses a persistent session (so the broker
queues rather than immediately drops a publish to a currently-disconnected
subscriber; see §1.4), and different brokers MAY differ in exactly how
strictly they enforce it (this binding does not require conformance
testing against every broker implementation, only that the property is
set correctly). §8.3's idempotent-receiver window and the requester's own
`RequestCorrelator` timeout (which governs when the *caller* gives up,
independent of what the broker does with the message) remain the
guarantees an implementation can actually depend on; message expiry is
this binding's best-effort reduction of *how often* a late execution can
even become possible, not a substitute for either of the other two.

**[B8.10]** Message expiry applies to requests only. A retained document
carries none (B5.10): its `ttlMs` is a cache hint inside the payload, and
§8.8 does not turn it into a transport-level expiry.

## §9. Security

This section is the trust model behind random request ids
([ADR-0007](../adr/0007-random-request-ids.md)); `SECURITY.md` states it for
the reference implementation. It is also the normative answer to
what §2.5 and §5.4 already say informally throughout this document:
neither a device id nor a self-reported `Implementation`/presence document
authenticates anything. Nothing in §1–§8 above changes if this section's
requirements are unmet — this binding is functionally complete without
transport security — but nothing in §1–§8 is *safe to deploy* without it
either, which is the distinction this section exists to make explicit.

**[B9.1] MQTT is not a security boundary by itself.** A plaintext,
unauthenticated MQTT connection (`tcp://`, no username/password, no client
certificate) MUST NOT be used for anything but local development and
testing. Any deployment where devices are not all on a single
physically-trusted network MUST use TLS (`ssl://`/`mqtts://`) for the
broker connection.

**[B9.2] TLS is REQUIRED for any deployment spanning an untrusted network.**
When used, TLS MUST be configured to verify the broker's certificate (no
`insecure`/certificate-verification-disabled mode outside local
development) — an unverified TLS connection defeats the guarantee TLS
exists to provide (protection against an on-path attacker impersonating
the broker) while adding the *appearance* of security. This binding does
not mandate a specific TLS version or cipher suite beyond "whatever the
platform's MQTT client library and MQTT5 broker both currently consider
acceptable" — that is a moving target this document does not attempt to
pin, and is better delegated to the underlying TLS library's own defaults.

**[B9.3] Broker-level authentication and per-topic authorization are
REQUIRED for any multi-tenant or internet-reachable deployment.** MQTT
brokers commonly support username/password, client-certificate, or
token-based client authentication, plus a per-client, per-topic ACL
(publish/subscribe permission by topic pattern). A deployment MUST
configure its broker so that a device can only publish to the request/
response/presence/capability/tools/resource topics (§2) that correspond to
its own device id, and only subscribe to the filters its role legitimately
needs (its own request filter if serving, its own response filter if
calling, plus the discovery filters §2.2 names — those are, by design,
readable by every peer). Nothing at the MQTT protocol level enforces this
by default; a broker with no ACL configured lets any connected client
publish to or subscribe to any topic, including another device's request
topic — impersonating it entirely.

**[B9.4] A device id is a topic address, authorized (or not) entirely by
broker ACL — never by anything in the MCP payload itself.** This restates
§2.5 normatively: the ACL described in B9.3 is the *only* thing standing
between "device `sensor7` published to `mcp/sensor7/rpc/response`" and "any
client on the broker published to `mcp/sensor7/rpc/response` claiming to be
`sensor7`." An implementation MUST NOT treat a message's mere arrival on a
device's own topics as proof of that device's identity — only a
correctly-configured broker ACL provides that, and only for as long as the
ACL is correctly configured and the client's own broker credentials have
not been compromised.

**[B9.5] `Implementation`/presence self-reports remain non-authenticating
even under B9.1–B9.4.** TLS and broker ACLs authenticate a *connection* (the
broker knows which authenticated client published to which topic); they
say nothing about whether the JSON-RPC-level `clientInfo`/`serverInfo` or a
presence document's `implementation` field are truthful. This binding
defines no mechanism for verifying self-reported identity content — an
application that needs that MUST layer its own verification (e.g. a signed
payload, or an out-of-band identity check) on top of what this binding
provides; this section is intentionally silent on how, since that is
deployment-specific and outside MQTT/MCP's own scope. Note that the base
spec itself states this at SHOULD NOT strength (*"Implementations SHOULD
NOT use them to change behavior... and SHOULD NOT rely on them for
security decisions"*) — this binding's own MUST NOT (here and in B2.5) is
a deliberately stricter restatement, not a misquotation of the spec's own
wording.

**[B9.5a] The spec's Authorization framework does not apply to this
binding.** MCP's OAuth-based Authorization specification is scoped
explicitly to HTTP-based transports (bearer tokens on HTTP requests); it
has no MQTT analogue and this binding does not attempt to adapt it. Per
AGENTS.md's out-of-scope list, a minimal MQTT-appropriate security posture
(TLS-PSK or equivalent) is a later decision, not designed yet — B9.1–B9.4
above are this binding's entire security story today.

**[B9.5b] Tool-specific security obligations from `server/tools` apply
in full and are not restated or weakened by anything in this binding.**
The base spec requires a `tools/call` implementation to *"Validate all
tool inputs,"* *"Implement proper access controls,"* *"Rate limit tool
invocations,"* and *"Sanitize tool outputs,"* and recommends *"there
should always be a human in the loop with the ability to deny tool
invocations."* Nothing about running `tools/call` over this MQTT binding
changes any of that — these are handler-author obligations regardless of
transport, and this binding's own `protocol::ToolRegistry` (schema
validation only) does not implement rate limiting, output sanitization, or
human-in-the-loop confirmation on a caller's behalf. An application with a
tool whose invocation has real-world side effects MUST provide these
itself.

**[B9.6] Retained documents (§5) and resource delivery (§6) inherit
whatever the broker ACL permits.** A retained message readable by any
subscriber authorized to that topic filter carries the same confidentiality
properties as the broker's own ACL grants — this binding provides no
payload-level encryption or access control beyond what §9.1–§9.3 already
require of the transport. §5.11's `cacheScope: "private"` suppression rule
protects against a document being placed in *retained storage at all*, not
against a legitimately-subscribed-but-untrusted peer reading a live
delivery; if a deployment's ACL grants a peer read access to a topic, that
peer can read anything published there, retained or not. This restates the
base spec's own caching guidance directly: *"servers MUST apply
appropriate per-primitive access controls, and MUST NOT rely on
`cacheScope` alone to prevent unauthorized access."* `cacheScope` is a
protocol-level hint about whether a result MAY be cached at all, never a
substitute for the broker ACL that is this binding's only actual access
control (B9.3).

**[B9.7] This binding does not define confidentiality or integrity for
payload contents beyond what TLS (B9.2) already provides in transit.**
There is no message-level signing or encryption scheme in this binding. An
implementation with a stronger requirement (end-to-end encryption between
devices even when the broker itself is not fully trusted) MUST layer its
own mechanism on top of the JSON-RPC payload; this binding's job is
addressing and correlation, not confidentiality.

## §10. Conformance

Every item below needs a conformance test that cites its item number.
The reference implementation's tests are in `tests/conformance/` (B1.7
and B5.20 are in `tests/paho/`: one is a property of the Paho port, the
other of `examples/mesh_janitor`). Each check is
written `MCP_CONFORM("B4.2", ...)`, and the `conformance_coverage` test
fails if an item that is not EXEMPT has no such check, or if a test cites
an item missing from this table.
**EXEMPT** marks an item with no corresponding project-code artifact to
test — either a real-broker-only behavior covered by transport or
real-broker tests (most of §1), or a deployment/operator obligation this library's own code
cannot verify (most of §9, and every §7 item — §7 is additionally OPTIONAL
and deliberately unimplemented, see AGENTS.md). An EXEMPT item is still
listed; it is not silently omitted.

| Item | Status |
| --- | --- |
| B1.1 | EXEMPT — transport behavior |
| B1.2 | EXEMPT — see `src/port/paho/` |
| B1.3 | EXEMPT — deployer guidance |
| B1.4 | Tested |
| B1.5 | Tested |
| B1.6 | Tested |
| B1.7 | Tested |
| B2.1 | Tested |
| B2.2 | Tested |
| B2.3 | Tested |
| B2.4 | Tested |
| B2.5 | Tested |
| B2.6 | Tested |
| B3.1 | Tested |
| B3.2 | Tested |
| B3.3 | Tested |
| B3.4 | Tested |
| B4.1 | Tested |
| B4.2 | Tested |
| B4.3 | Tested |
| B4.4 | Tested |
| B4.5 | Tested |
| B5.1 | Tested |
| B5.2 | Tested |
| B5.3 | Tested |
| B5.4 | Tested |
| B5.5 | Tested |
| B5.6 | Tested |
| B5.7 | Tested |
| B5.8 | Tested |
| B5.9 | Tested |
| B5.10 | Tested |
| B5.11 | Tested |
| B5.12 | Tested |
| B5.13 | Tested |
| B5.14 | Tested |
| B5.15 | Tested |
| B5.16 | Tested |
| B5.17 | Tested |
| B5.18 | Tested |
| B5.19 | Tested |
| B5.20 | Tested |
| B6.1 | Tested |
| B6.2 | Tested |
| B6.3 | Tested |
| B6.4 | Tested |
| B6.5 | Tested |
| B6.6 | Tested |
| B6.7 | Tested |
| B6.8 | Tested |
| B7.1 | EXEMPT — OPTIONAL, unimplemented |
| B7.2 | EXEMPT — OPTIONAL, unimplemented |
| B7.3 | EXEMPT — OPTIONAL, unimplemented |
| B7.4 | EXEMPT — OPTIONAL, unimplemented |
| B7.5 | EXEMPT — OPTIONAL, unimplemented |
| B7.6 | EXEMPT — OPTIONAL, unimplemented |
| B8.1 | Tested |
| B8.2 | Tested |
| B8.3 | EXEMPT — real-broker behavior |
| B8.4 | EXEMPT — guidance, see B8.5 |
| B8.5 | Tested |
| B8.6 | Tested |
| B8.7 | Tested |
| B8.8 | Tested |
| B8.9 | EXEMPT — see B8.5 |
| B8.10 | EXEMPT — structural, see B5.10 |
| B9.1 | EXEMPT — deployment guidance |
| B9.2 | EXEMPT — deployment guidance |
| B9.3 | EXEMPT — deployment guidance |
| B9.4 | Tested |
| B9.5 | EXEMPT — see B5.4 |
| B9.5a | EXEMPT — deployment guidance |
| B9.5b | EXEMPT — guidance, see server/tools spec |
| B9.6 | EXEMPT — deployment guidance |
| B9.7 | EXEMPT — deployment guidance |

**Summary:** 75 items; 54 have a behavioral test, 21 are EXEMPT (6 of
which are §7's OPTIONAL, unimplemented cancellation items; the other 15
describe real-broker-only or deployment and operator behavior that this
library's own test suite cannot exercise).
