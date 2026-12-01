# Security Policy

## Supported versions

| Version | Supported |
| --- | --- |
| `main` | Yes |
| Latest 0.x release | Yes |
| Older 0.x releases | No |

Until 1.0, fixes go to `main` and ship in the next release. Older releases
do not get backported fixes.

## Reporting a vulnerability

Please do not open a public issue for a suspected vulnerability. This
library reads untrusted network input, so a public report describes the
attack before a fix exists.

Report it privately, in either of these ways:

- **GitHub:** the "Report a vulnerability" button under this repository's
  Security tab.
- **Email:** danieldafnis@gmail.com.

Please include:

- the affected version or commit,
- the correlation mode (`Mqtt5Properties` or `TopicPair`),
- the broker and its version,
- whether the attack needs publish rights on the broker,
- steps to reproduce, if you have them.

The publish-rights question matters because of the trust model below. It
decides whether the report is a bug in this library or a deployment that
runs outside its assumptions.

One person maintains this project in their spare time, so there is no
formal response time. Expect an acknowledgement within a week, and a fix or
a written decision within a month. If you hear nothing for two weeks, you
may open a public issue that says only "sent a private report, no reply".
Coordinated disclosure is appreciated; a disclosure date can be agreed once
the report is triaged.

## Trust model

The library reads untrusted network input on devices that may control
physical hardware. This section says what it defends against and what it
does not. The normative version is §9 of the
[MQTT binding](docs/architecture/mqtt-binding.md#9-security).

### What is assumed

- **The broker is trusted.** It sees every message in plaintext at the
  application layer and can read, drop, delay, reorder or forge any of
  them. Nothing in this library detects a malicious broker.
- **Broker ACLs are the authorization.** The only thing that stops a peer
  from publishing a request to `mcp/<device>/rpc/request`, or a forged reply
  to `mcp/<device>/rpc/response`, is the broker's topic ACL. On an open
  broker, every peer can call every tool on every device.
- **TLS protects the connection.** Your application sets up TLS when it
  connects its MQTT client (Paho's SSL options, `mqtts://` on ESP-IDF). The
  library never opens the connection itself
  ([ADR-0002](docs/adr/0002-portable-core-and-thin-ports.md)), so it cannot
  enforce TLS or detect that it is missing.

### What is not provided

- **No authentication.** MCP 2026-07-28 is stateless: there is no
  handshake, session or negotiated identity. Deciding which peers may call
  which tools is up to the application, usually through per-client broker
  ACLs.
- **No message signing.** Messages are neither signed nor MAC'd. A peer
  that may publish to a reply topic can forge a reply.
- **A device id is an address, not an identity.** `transport::DeviceId`
  only checks the grammar `[A-Za-z0-9_-]{1,64}`
  ([ADR-0005](docs/adr/0005-topic-scheme-and-device-ids.md)). That stops a
  device id from changing a topic's structure. It says nothing about who
  is using the id.
- **`clientInfo`, `serverInfo` and presence documents are self-reported.**
  The library makes no decision based on them, and neither should your
  code. `protocol::Implementation` (the self-report) and
  `transport::DeviceId` (the address) are separate types so that one cannot
  silently stand in for the other.
- **No replay protection.** `DedupWindow` makes a QoS 1 redelivery
  harmless: the handler runs once. It is not a defence against a deliberate
  replay. It holds replies for 30 seconds by default, so a request replayed
  later runs again.

### Forged replies

A stateless protocol has no session to check a reply against, so the
JSON-RPC request id is the only thing that ties a reply to its call. Anyone
who can publish to a device's reply topic and guess an in-flight id can
inject a reply the caller will accept.

Request ids are random by default
([ADR-0007](docs/adr/0007-random-request-ids.md)), which makes blind
guessing expensive. It does not make a forged reply detectable: a peer that
can see the traffic can read the id. Only broker ACLs and TLS prevent that.

### Clearing discovery documents

Capability and catalogue documents stay retained until they are replaced
or cleared ([ADR-0035](docs/adr/0035-keep-discovery-documents-until-cleared.md)).
A cleaner such as `examples/mesh_janitor` needs publish rights on every
device's discovery topics. Give those rights to the cleaner alone, not to
ordinary devices, since a client with them can erase any device's
documents.

### Deploying outside these assumptions

On a shared or public broker, or wherever peers do not trust each other,
the library is not enough on its own. You need at least:

- per-device broker credentials,
- topic ACLs that let a device publish only on its own topics,
- TLS with certificate verification turned on.

Authenticating MCP peers, as opposed to MQTT clients, is out of scope.

## What a report can cover

**In scope:**

- memory-safety bugs, crashes, or unbounded memory or CPU use that a peer
  can cause with the content of an MQTT payload (for example through
  `mcp::jsonrpc::parse`, `mcp::json::Value` or topic handling),
- anything that makes the library bypass or weaken a correctly configured
  broker ACL.

**Out of scope:**

- a malicious or compromised broker,
- forged traffic from a peer that already has the publish rights to send
  it; the trust model allows that,
- a peer with legitimate publish rights sending a high volume of valid
  messages; rate limits belong on the broker,
- attacks that need physical access to a device.

## Hardening already in place

These limit damage from bad input. They are not authentication.

- **Every inbound buffer has a limit** (`include/mcp/config.hpp`:
  `MCP_MAX_PAYLOAD_BYTES`, `MCP_MAX_TOPIC_LEN`, `MCP_MAX_PENDING_REQUESTS`,
  `MCP_MAX_TOOLS`, `MCP_MAX_METHODS` and others). Input that does not fit
  is refused and reported, never truncated, and each refusal has a test.
- **No allocation after start-up in the embedded profile.** It also builds
  without exceptions or RTTI
  ([ADR-0004](docs/adr/0004-two-build-profiles.md)).
- **Device ids are checked before they go into a topic**, so a `/`, `+` or
  `#` in an attacker's id cannot reshape a topic.
- **Malformed payloads are dropped without a reply** (binding item B3.2,
  covered by the conformance tests).
- **The parsers are fuzzed.** `tests/fuzz/` fuzzes JSON-RPC parsing and
  message routing with both JSON backends. The test suite also runs clean
  under ASan and UBSan.
