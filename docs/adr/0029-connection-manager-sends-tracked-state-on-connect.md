# ADR-0029: Send tracked subscriptions and retained publishes only from `on_connected()`

- **Status:** Accepted
- **Date:** 2026-11-12
- **Related:** ADR-0002, supersedes ADR-0013, `include/mcp/transport/connection_manager.hpp`,
  `src/transport/connection_manager.cpp`, `tests/test_connection_manager.cpp`, `tests/test_mcp_node.cpp`

## Context

ADR-0013 made `transport::ConnectionManager` an `ITransport` decorator that
remembers subscriptions and retained publishes and replays them from
`on_connected()`. It also forwarded each of them to the port at once, in any
state. That sent everything twice on connect:

- **ESP-IDF.** The example calls `McpNode::start()` before the MQTT client
  starts, so the first `MQTT_EVENT_CONNECTED` finds the handler and documents
  in place. esp-mqtt refuses a subscribe while disconnected and logged
  `Client has not connected` once per filter. It queues a QoS 1 publish
  instead, so each retained document reached the broker from the queue and
  again from the replay.
- **Paho.** The examples connect, call `start()`, then call `on_connected()`.
  `start()` sent every document and subscription, and `on_connected()` sent
  them again. Measured with `echo_server` against Mosquitto: capability and
  tools twice each.

Both are harmless for retained, idempotent documents, but they double the
connect traffic and put false errors in every ESP32 boot log.

## Decision

`transport::ConnectionManager` wraps a port and is handed to `McpNode` in its
place. It tracks two states, `kDisconnected` (the initial state) and
`kReady`.

- `subscribe()` remembers the filter, up to `max_filters` (at most
  `MCP_MAX_TRACKED_FILTERS`). It forwards it to the port only in `kReady`;
  otherwise `on_connected()` sends it.
- `publish()` stores a retained message, keyed by topic so a newer one
  replaces the older in place, in one `MCP_CONNECT_PUBLISH_BYTES` buffer
  (`detail::record_list`). It forwards it only in `kReady`; otherwise it
  returns `true` and `on_connected()` sends it.
- Anything that cannot be tracked is forwarded at once in any state: a filter
  past `max_filters`, a retained publish that does not fit, and every
  non-retained publish (requests and replies).
- `unsubscribe()` stops tracking the filter and is forwarded in any state,
  because a persistent session may still hold the filter on the broker.
- The application calls `on_connected()` when the connection becomes usable,
  including once for a client that was already connected when the manager
  was built. It sends every filter, then every stored publish, then enters
  `kReady`. `on_disconnected()` returns to `kDisconnected`.

`rejected_subscribe_count()` and `rejected_connect_publish_count()` count
what was sent but will not be replayed.

## Alternatives considered

- **Skip subscribes in the ESP-IDF port while disconnected, and set
  `CONFIG_MQTT_SKIP_PUBLISH_IF_DISCONNECTED`.** It fixes only the ESP-IDF
  port, leaves the Paho duplicates, and makes the port track a connection
  state the manager already has.
- **Keep forwarding, and drop only failed sends.** The port cannot tell a
  send it will retry (esp-mqtt's QoS 1 queue) from one it refused, so the
  manager cannot tell whether a replay is a duplicate.
- **Leave it.** The duplicates are harmless, but the false errors in every
  boot log hide real ones.

## Consequences

- Each tracked subscription and retained document is sent once per connect.
  On an ESP32-S2 the boot log has no `Client has not connected` errors, and
  the broker received presence, capability and tools once each.
- An application that builds the manager around a connected client and never
  calls `on_connected()` no longer subscribes or announces anything. All
  examples already call it, and the header now says it is required.
- A retained `publish()` before the first connect returns `true` without
  reaching the port. Its delivery is reported only by the later send.
- The manager has no lock. A `publish()` or `subscribe()` from another task
  that overlaps `on_connected()` can be stored after the replay has read the
  store, yet see `kDisconnected`, and then waits for the next connect. Under
  ADR-0013 it would have been sent anyway. Calls from other tasks must not
  overlap `on_connected()`, the same rule as for adding tools after `start()`.
