# ADR-0013: Replay subscriptions and retained publishes from a `ConnectionManager` decorator

- **Status:** Superseded by ADR-0029
- **Date:** 2026-11-04
- **Related:** `include/mcp/transport/connection_manager.hpp`, `include/mcp/detail/record_list.hpp`

## Context

With a clean session, a broker forgets a client's subscriptions when the
connection drops, and retained documents may have expired or been cleared
by the Last Will. Every port would otherwise need its own replay logic,
which contradicts thin ports (ADR-0002). Reconnect policy (backoff,
networking) is platform-specific and stays with the application.

## Decision

`transport::ConnectionManager` is itself an `ITransport` that wraps a port.
The application hands it to `McpNode` instead of the port.

- `subscribe()` forwards the call and remembers the filter, up to
  `max_filters` (at most `MCP_MAX_TRACKED_FILTERS`).
- `publish()` forwards the message, and also stores it when it is retained.
  Stored publishes are keyed by topic, so a newer one replaces the older
  in place. They sit in one fixed buffer of `MCP_CONNECT_PUBLISH_BYTES`
  (`detail::record_list`), each taking only its own size.
- The application calls `on_connected()` and `on_disconnected()` from its
  client's events. `on_connected()` replays every filter, then every
  stored publish.

Anything that does not fit is still sent live. It just won't be replayed,
and `rejected_subscribe_count()` and `rejected_connect_publish_count()`
count those cases.

## Alternatives considered

- **Add reconnect hooks to `ITransport`.** Every port would grow, and every
  port would have to implement them.
- **Persistent broker sessions.** Not every broker or client supports them
  well, and they don't restore expired retained messages.

## Consequences

- Ports stay minimal, and replay logic is tested once, against the fake
  broker.
- The application must wire up connect and disconnect events, as both
  examples show.
- A replayed retained publish carries its original expiry again, so
  replaying refreshes it on the broker.
