# ADR-0030: Retain resources and prompts documents, and grant their list changes through them

- **Status:** Accepted
- **Date:** 2026-11-13
- **Related:** ADR-0014, ADR-0015, ADR-0016, ADR-0029, `include/mcp/node/capability.hpp`, `include/mcp/protocol/subscriptions.hpp`, [MQTT binding](../architecture/mqtt-binding.md) B5.14 and B6.8

## Context

In MCP 2026-07-28 a client asks for catalogue-change notifications with
`subscriptions/listen`, and the server answers with the filters it grants.
A granted filter is a promise that the client will learn about changes.
ADR-0015 answers that request with one reply and keeps no state per
subscriber. A client learns about tool changes by subscribing to the
retained `mcp/<device>/tools` document, which is republished on every
catalogue change.

`resources/*` and `prompts/*` were added later (ADR-0016), but they had no
retained document. So `resourcesListChanged` and `promptsListChanged` were
always declined, and `install_resources()`/`install_prompts()` declared
`listChanged: false`. A peer could read those catalogues but could not
find out when they changed without polling.

Other constraints:

- New retained topics change the wire format, so the binding needs a new
  minor version.
- No per-peer state (AGENTS.md), so the device cannot push a notification
  to each listener.
- `ResourceRegistry` and `PromptRegistry` are owned by the application
  and have no change observer. `McpServer` did not keep a pointer to them.
- On the ESP32 the retained documents are kept for reconnect replay in a
  `ConnectionManager` store of `MCP_CONNECT_PUBLISH_BYTES` (6 KB by
  default in Kconfig).

## Decision

Two more retained documents are published, built the same way as the
tools document (ADR-0014):

- **Resources** on `mcp/<device>/resources`: the bare `resources/list`
  result, built by `node::resources_document()`.
- **Prompts** on `mcp/<device>/prompts`: the bare `prompts/list` result,
  built by `node::prompts_document()`.

Each is built from the registry's own `build_list_result()` and stamped
like a live reply, so its bytes are the `result` of a live list request.
`topic::resources()`, `prompts()`, `resources_filter()`, `prompts_filter()`,
`device_from_resources()` and `device_from_prompts()` build and parse the
topics.

`McpServer::install_resources()` and `install_prompts()` keep a pointer to
the registry and its list TTL, exposed as `resources_registry()` and
`prompts_registry()`, and now declare `listChanged: true`.
`resources.subscribe` stays `false`, because per-resource update delivery
is not implemented.

`McpNode::publish_capabilities()` publishes the documents of every
installed registry after the capability and tools documents. When a
document is published:

- **After `start()`:** the new `McpNode::install_resources()` and
  `install_prompts()` wrappers republish, as `add_tool()` does.
- **When a registry changes:** the application calls
  `publish_capabilities()`. This is the rule the binding (B5.13) already
  states for a tools registry installed with `install_tools()`.
- **After a reconnect:** `ConnectionManager` replays the documents, like
  every retained publish (ADR-0029).

The document is published whenever a registry is installed, even an empty
one. The capability document already says whether the catalogue exists, so
an empty list is accurate. This differs from the tools rule (B5.7), which
publishes nothing until a tool exists.

The `subscriptions/listen` handler grants each list-change filter under one
rule: it was requested, and the server declares that catalogue's
`listChanged: true`. `resourceSubscriptions` is never granted.

`McpNode::subscribe_resources()` and `subscribe_prompts()` report peers'
documents through `mcp/+/resources` and `mcp/+/prompts`, mirroring
`subscribe_tools()`.

The resources document carries resources only, not templates. A reader
that tracks `resources/templates/list` fetches it again when a new
resources document arrives. Every `publish_capabilities()` sends the
resources document again even when only a template changed, so that
arrival is the signal.

The binding moves to 1.1.0 with two new items: B5.14 for the documents and
B6.8 for the grants. Items that named only the tools document are updated.

The single-reply answer to `subscriptions/listen` is unchanged from
ADR-0015. The handler replies once, with the granted filters and
`_meta.subscriptionId` set to the request id, and answers bad params with
`-32602`. Only ADR-0015's rule that resources and prompts are always
declined is replaced. Because that rule is part of its decision, this
record supersedes ADR-0015.

## Alternatives considered

- **Keep declining both filters.** This is the old behaviour. Clients must
  poll `resources/list` and `prompts/list`, which costs a round trip per
  device per poll, while discovery of tools needs none.
- **Put all three catalogues in one retained document.** One topic per
  device instead of three, but the document would no longer equal any live
  result (B5.8), a change to one catalogue would resend all of them, and
  the tools topic is already 1.0 wire format.
- **Add the templates list to the resources document, or retain it on its
  own topic.** Adding it to the document breaks byte equality with
  `resources/list`. A fourth topic costs another slot in the reconnect
  store for a list that rarely changes on a device.
- **Publish automatically when a registry changes.** The registries have
  no observer, and adding one puts a callback and its storage in every
  registry. `add_tool()` gets this behaviour only because it goes through
  `McpNode`. A resource or prompt added through the node could get the same
  treatment later without changing the wire format.
- **Publish nothing for an empty registry, as for tools.** A reader then
  can't tell "nothing to list" from "not published yet" without checking
  the capability document, which it needs anyway to see `listChanged`.

## Consequences

- A client gets resource and prompt catalogue changes with no request,
  the same way it gets tool changes, and the device still keeps no state
  per subscriber.
- The promise is kept only if the application calls
  `publish_capabilities()` after changing an installed registry. Forgetting
  to call it leaves a stale document until its TTL expires. This is the
  same contract as `install_tools()`, and it is documented on both
  `install_*()` methods.
- The reconnect store holds up to five retained documents instead of
  three. Each takes only its own size, but on the ESP32 a large resources
  or prompts list can fill the default 6 KB, and a document that doesn't
  fit is not replayed (`rejected_connect_publish_count()`).
- `ResourceRegistry` and `PromptRegistry` do not check that the list fits
  `MCP_MAX_PAYLOAD_BYTES`, as `add_tool()` does for tools. When this was
  written, a list that didn't fit was published as an empty payload
  (ADR-0024), which cleared the retained topic. ADR-0032 changed that: the
  list is refused, its previous document stays, and the caller is told.
- ADR-0014's known gap applies to the new documents: they expire after
  their TTL, and nothing republishes them on a timer.
- Backing out means declaring `listChanged: false` again, removing the
  grants and publishing an empty retained payload to clear the topics.
  1.1.0 readers already handle a missing document.
