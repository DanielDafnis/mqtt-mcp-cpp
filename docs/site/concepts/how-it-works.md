# How it works

This page explains what travels over the broker: the topics, how a reply finds
its caller, how devices find each other, and what happens when messages are
late, repeated or lost. The exact rules are in the
[MQTT binding](../docs/architecture/mqtt-binding.md), a specification that
another implementation could follow. This page is the readable version.

## Devices and topics

Every device has a **device id**: 1 to 64 characters from letters, digits, `-`
and `_`. The id is an address, not an identity. It decides which topics a
device listens on and nothing else.

All topics sit under `mcp/<device>/`:

| Topic | Retained | What it carries |
| --- | --- | --- |
| `mcp/<device>/rpc/request` | no | Requests sent to the device |
| `mcp/<device>/rpc/response` | no | Replies to requests the device sent |
| `mcp/<device>/presence` | yes | Whether the device is online, and who it says it is |
| `mcp/<device>/capability` | yes | What the device supports (the `server/discover` result) |
| `mcp/<device>/tools` | yes | Its tool list (the `tools/list` result) |
| `mcp/<device>/resources` | yes | Its resource list, if it serves resources |
| `mcp/<device>/prompts` | yes | Its prompt list, if it serves prompts |
| `mcp/<device>/res/<id>` | no | Updates to one resource, for subscribers |

Every message body is one JSON-RPC 2.0 message, except the retained
documents, which are the bare result object.

## Requests and replies

MQTT is publish and subscribe: it has no built-in idea of a reply. The library
adds one in two ways, called **correlation modes**. A device picks one when it
connects and uses it for every request.

**`Mqtt5Properties`** is the normal mode, for an MQTT 5 broker. The request
carries two MQTT 5 properties: the topic to reply on, and a token to copy into
the reply.

```{mermaid} Mqtt5Properties: the request says where to reply.
sequenceDiagram
    participant A as Caller "pc"
    participant B as Broker
    participant S as Device "sensor7"
    A->>B: PUBLISH mcp/sensor7/rpc/request<br/>response_topic = mcp/pc/rpc/response<br/>correlation_data = request id
    B->>S: request
    S->>B: PUBLISH mcp/pc/rpc/response<br/>correlation_data copied back
    B->>A: reply
```

**`TopicPair`** is the fallback for MQTT 3.1.1, which has no such properties.
The caller's id goes into the topic instead: the request is published to
`mcp/sensor7/rpc/request/pc` and the reply to `mcp/pc/rpc/response/sensor7`.

A device answers in the mode the request arrived in, so the two can share a
broker.

Request ids are random, not counted from 1, so a caller that restarts does not
reuse the ids of its previous run.

## Finding devices without asking

A device publishes its description as **retained** messages. The broker keeps
the last retained message on each topic and hands it to every new subscriber.
So a newcomer subscribes to `mcp/+/presence` and immediately receives one
message per device, with no request sent and nothing for a sleeping device to
answer.

```{mermaid} Discovery: the broker replays what each device left behind.
sequenceDiagram
    participant S as Device "sensor7"
    participant B as Broker
    participant A as Newcomer
    S->>B: CONNECT, with a Last Will:<br/>presence = offline
    S->>B: PUBLISH retained presence, capability, tools
    Note over B: keeps the latest of each
    A->>B: SUBSCRIBE mcp/+/presence, mcp/+/tools
    B->>A: sensor7's presence and tools, at once
    Note over S: power is cut
    B->>A: sensor7's Last Will: offline
```

- **Presence** says the device is online, its self-reported name and version,
  and the MCP revision it speaks. The device registers a **Last Will** with
  the broker when it connects, so if it disappears without saying goodbye the
  broker itself publishes "offline" for it.
- **Capability** and the **tools**, **resources** and **prompts** documents
  are the same results a caller would get by asking with `server/discover`,
  `tools/list` and so on.
- A device republishes its documents whenever it reconnects and whenever its
  tools change.

In code, `McpNode::subscribe_presence()`, `subscribe_tools()` and their
siblings deliver these documents to a callback. The node keeps no table of
peers; what to remember is the application's choice.

The documents have no expiry: the broker keeps each one until its device
replaces it. A device that is asleep or switched off therefore still shows
what it offers, and its missing presence shows that it is not reachable
right now.

For devices that are gone for good, `examples/mesh_janitor` is a small
program to run beside the broker. It clears the documents of a device that
has been offline for longer than a set time (one day by default), and of
every offline device when it is stopped cleanly. It never touches a device
that is online. A broker without persistence, which is Mosquitto's default,
also drops every retained message when it restarts; devices publish theirs
again when they reconnect.

## Stateless by design

MCP 2026-07-28 has no session and no handshake. Each request carries the
caller's protocol version, capabilities and identity in a `_meta` field, and a
server answers from that alone.

The consequence for a small device is direct: it stores **nothing per
caller**. Fifty callers cost the same memory as one. The only state that
exists is local and bounded: the requests this device is waiting on, and a
short cache of recent replies.

Changes are followed the same way. `subscriptions/listen` does not hold a
stream open. The reply tells the caller which retained topics to subscribe to,
and the broker delivers the changes.

## Delivery

Requests and replies use **QoS 1**: the broker delivers each at least once, so
a message can arrive twice but is not silently dropped.

- **Duplicates.** A device remembers its recent replies, keyed by caller and
  request id. If the same request arrives again it sends the same reply and
  does not run the tool a second time. The memory is bounded (16 KB and 30
  seconds by default), so a duplicate that arrives after that runs again.
- **Late requests.** Each request carries an expiry equal to the caller's
  timeout. If the target is offline for longer than that, the broker discards
  the request instead of delivering it late.
- **No reply.** The caller's callback always runs exactly once: with the
  reply, with a JSON-RPC error from the device, or with a **local failure**
  such as `Timeout`. Local failures never look like errors the peer sent.
- **Reconnects.** After a connection drops, `ConnectionManager` subscribes
  again and republishes the device's retained documents.

## Errors and refusals

A device answers a bad request with a standard JSON-RPC error: `-32601` for an
unknown method, `-32602` for an unknown tool. Arguments that do not match a
tool's schema get a normal reply flagged as a tool error, so the caller can
read what was wrong. Malformed JSON gets no reply at all, since there is
nothing to address one to.

Limits are enforced by refusing, never by cutting. A request larger than
`MCP_MAX_PAYLOAD_BYTES` is rejected, a tool whose description is too long is
not added, and a tool list too large for one message is not published. Each
refusal is reported to the code that caused it, as a result the compiler
insists on being read.
