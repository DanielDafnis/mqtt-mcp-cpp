# ADR-0031: Register before the MQTT client starts, then use a node only from its message thread

- **Status:** Accepted
- **Date:** 2026-11-13
- **Related:** ADR-0009, ADR-0010, ADR-0029, ADR-0030, `include/mcp/node/mcp_node.hpp`, `include/mcp/transport/connection_manager.hpp`, `examples/esp32_tool_server/main/main.cpp`

## Context

A node is used from two threads once its MQTT client runs:

- **The message thread** is the thread the transport delivers messages
  on: Paho's callback thread, or the esp-mqtt task on the ESP32. It calls
  `McpNode::route()`, which runs the server (dispatcher, registries,
  `capabilities_`, the reply buffer and de-duplication window) and the
  client (the correlator's pending table). The same thread calls
  `ConnectionManager::on_connected()` and `on_disconnected()`, which touch
  the connect-publish store and the tracked filters.
- **The application's own thread** (`main()`, or `app_main` on the
  ESP32) calls `add_tool()`, `install_resources()`, `install_prompts()`,
  `publish_capabilities()`, `call_tool()` and `tick()`.

None of these objects has a lock, so the two threads race on shared data.
The worst case is `add_tool()`: it checks that `tools/list` still fits by
serializing into the same buffer a reply is built in, so a tool added
while a request is being answered can corrupt that reply.

Three fixes were considered:

- **S: state the threading rule.** Register before the client starts, then
  use the node only from the message thread.
- **M: lock inside the core.**
- **C: hand application calls to the message thread.**

M deadlocks on the ESP32. esp-mqtt holds its recursive `api_lock` while it
runs event handlers, and `esp_mqtt_client_publish()` takes the same lock.
A node mutex would therefore be taken in the opposite order on each
thread:

- the esp-mqtt task holds `api_lock`, then waits for the node lock in
  `route()`;
- the application thread holds the node lock in `add_tool()`, then waits
  for `api_lock` in the publish of the tools document.

Avoiding that means never publishing while the node lock is held, which
moves every publish out of the core's call paths.

C moves work onto the esp-mqtt task with `esp_mqtt_dispatch_custom_event()`.
It needs no core change, but it has costs of its own:

- **It can freeze the esp-mqtt task.** esp-mqtt's event queue holds one
  event by default, and esp-mqtt posts its own events into that queue with
  no timeout. A queued job leaves no room, so esp-mqtt waits forever for a
  slot that only it can free. C therefore needs
  `CONFIG_MQTT_USE_CUSTOM_CONFIG=y` and a larger
  `CONFIG_MQTT_EVENT_QUEUE_SIZE`.
- **A job can wait up to `MQTT_POLL_READ_TIMEOUT_MS`.** That is 1 s by
  default, because a posted event does not wake the task while it is
  waiting on the socket.

Today's devices don't need either. The ESP32 example and `echo_server`
register every tool before the client starts and never call another
device. `tool_client` already keeps every client call on one thread by
queueing Paho's messages to `main()`.

## Decision

The library is not thread-safe, and this rule is part of its public
contract:

1. **Register before the MQTT client starts.** Add tools, install
   registries and subscribe before the client starts, while the
   application's thread is the only one that knows the node. Nothing is
   shared yet, so nothing races, and no lock or hand-off is needed.
2. **After that, call the node only on the message thread.** That covers
   `add_tool()`, `install_*()`, `publish_capabilities()`, `call_tool()`,
   `call()` and `subscribe_*()`. Code running inside a tool handler or a
   reply callback is already on that thread.
3. **One exception for `tick()`.** It reads only the client's pending
   calls, so another thread may call it while the node makes no calls of
   its own. With an empty pending table, both threads only ever read it.
   This is how the ESP32 example and `echo_server` run their loops.

The rule is written where a user meets it:

- **`mcp_node.hpp`:** the file comment, the class description, and the
  description of every method it constrains.
- **The other classes:** `McpClient`, `McpServer` and `ConnectionManager`
  state that they are not thread-safe, and point to `McpNode`.
- **Wrong text removed:** `McpClient::tick()` no longer says "cap it if
  other threads call too", and the ESP32 example's run loop no longer
  mentions "a call made from another task". It now says why its `tick()`
  is safe and what a calling node must do instead.

No code changes. Locks (M) and a hand-off to the esp-mqtt task (C) are
deferred, not rejected. They wait until a device has to change its
catalogue or call other devices after its client starts, from a thread
that isn't the message thread.

## Alternatives considered

- **M: a recursive mutex supplied by the port, guarding `McpNode` and
  `ConnectionManager`.** On the ESP32 it deadlocks against esp-mqtt's
  `api_lock`, as described above. Fixing that means deferring every
  publish until the lock is released. It also adds a virtual lock call to
  every message, and a guard to about fifteen entry points that each have
  to be remembered.
- **C: run application calls on the esp-mqtt task through
  `esp_mqtt_dispatch_custom_event()`.** The core stays lock-free and
  unchanged. It needs the esp-mqtt configuration above or the task can
  freeze, it adds up to a second of latency per call, and a job must
  never wait for MQTT, because replies arrive on the same task. That cost
  isn't worth paying before a device needs it.
- **Copy every message to the application's thread (`tool_client`'s
  inbox).** This works on a hosted machine and is the pattern for a
  client there. On the ESP32 each queued message holds up to
  `MCP_MAX_PAYLOAD_BYTES` of extra RAM, and the copy delays every request
  a server answers.

## Consequences

- **No cost now:** today's examples already follow the rule, and no RAM,
  latency or locking is added.
- **Mistakes aren't caught.** Breaking the rule, for example by adding a
  tool from `app_main` after `esp_mqtt_client_start()`, is still a data
  race that nothing detects at runtime.
- **The ESP32 can't yet call other devices on its own initiative.** A
  call from `app_main` after start breaks the rule. A call made inside a
  tool handler is on the right thread, but then the example's `tick()` in
  `app_main` is no longer safe, because the pending table is no longer
  empty. Either way, the node needs its `tick()` and its calls on the
  esp-mqtt task, which is C. ADR-0033 later added `MessageTask` for
  exactly this.
- **Going further is additive.** C is a port and example change, with no
  change to the wire format or the core. M would add an optional
  constructor argument. Neither invalidates this rule, which stays true
  for any node built without them.
