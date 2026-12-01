# ADR-0015: Answer `subscriptions/listen` with one reply and grant only what retained topics deliver

- **Status:** Superseded by ADR-0030
- **Date:** 2026-11-04
- **Related:** `include/mcp/protocol/subscriptions.hpp`, ADR-0014

## Context

In MCP 2026-07-28, `subscriptions/listen` opens a long-lived stream of
change notifications. On MQTT, each request gets exactly one reply
(ADR-0006), and holding a stream open would mean per-client state.
Retained topics already deliver changes to subscribers.

## Decision

The handler answers once, with the notifications it grants and
`_meta.subscriptionId` set to the request id. It grants
`toolsListChanged` only, and only when the server declares
`tools.listChanged`, because the retained tools document is republished
on every catalogue change. A client gets the updates by subscribing to
`mcp/<device>/tools`. Prompts, resources and resource subscriptions are
always declined. Bad params get `-32602`.

`node::resource_update_notification()` builds a resource-update publish on
`mcp/<device>/res/<id>`, but nothing uses it yet.

## Alternatives considered

- **Simulate a held-open stream with repeated replies to one request.**
  This breaks the one-reply-per-request rule and needs per-client state.

## Consequences

- No state is kept per subscriber.
- Granting resource or prompt list changes needs retained documents for
  them first: a new topic, a node publish and a binding update.
