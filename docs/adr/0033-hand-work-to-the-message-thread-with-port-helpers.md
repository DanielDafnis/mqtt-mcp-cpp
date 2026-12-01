# ADR-0033: Give each port a helper that keeps the node on one thread

- **Status:** Accepted
- **Date:** 2026-11-13
- **Related:** ADR-0002, ADR-0010, ADR-0029, ADR-0031,
  `src/port/esp_idf/include/mcp/port/esp_idf_message_task.hpp`, `src/port/esp_idf/MessageTask.cpp`,
  `src/port/paho/include/mcp/port/paho.hpp`, `examples/esp32_tool_server/main/main.cpp`,
  `examples/echo_server/main.cpp`, `examples/tool_client/main.cpp`

## Context

ADR-0031 made one rule part of the contract: once the MQTT client runs, a
node is used only from the thread that delivers its messages. It left the
two ways of following that rule to the application:

- **On the ESP32 nothing could follow it for calls.** A call from
  `app_main` breaks the rule, and a call from a tool handler makes
  `tick()` in `app_main` unsafe. A device could serve tools but not call
  another device on its own initiative.
- **On a hosted machine every calling application wrote its own queue.**
  `tool_client` had a mutex and a deque by hand, and the README told
  users to copy it. Connection changes were not queued, so
  `ConnectionManager::on_connected()` still ran on a Paho thread while
  `main()` used the same manager.
- **The Paho examples never reconnected.** After a broker restart
  `echo_server` stayed offline, because nothing turned on Paho's
  automatic reconnect.

The two platforms need opposite hand-offs. On the ESP32 the message
thread is the esp-mqtt task, which the application cannot run code on
directly. On a hosted machine the application has a thread of its own and
copying a message to it costs nothing that matters.

## Decision

Each port ships one small helper beside its `ITransport`. The core does
not change, and neither does `EspMqttTransport` or `PahoTransport`.

### ESP32: `mcp::port::esp_idf::MessageTask`

- `post(job)` queues a job from any task, and the esp-mqtt task runs it.
  It returns `false`, queuing nothing, when `MCP_MAX_POSTED_JOBS` jobs
  (4 by default) are already waiting. The result is `[[nodiscard]]`.
- **Jobs live in a fixed table inside the helper**, behind a FreeRTOS
  mutex that is held only to move a job in or out. Nothing uses the heap.
- **The helper puts at most one event in esp-mqtt's event queue.** The
  event carries no job; it only tells the esp-mqtt task to drain the
  table. Posts made while that event is waiting add to the table and
  send nothing.
- **The freeze ADR-0031 describes cannot be built.** The header has an
  `#error` unless `CONFIG_MQTT_EVENT_QUEUE_SIZE` is at least 2. With one
  slot taken by the drain event at most, esp-mqtt always has a slot for
  its own event. The source file compiles to nothing without that
  setting, so a tools-only application needs no esp-mqtt options.
- **A refused event delays jobs and loses none.**
  `esp_mqtt_dispatch_custom_event()` does not wait for a free slot. When
  it fails, the jobs stay in the table and the next `post()` or
  `run_tick()` asks again.
- `run_tick(node)` asks for `node.tick()` on the esp-mqtt task and
  returns the wait the latest run reported. It is a flag, not a job, so a
  run loop that calls it every pass cannot fill the table.
- One drain runs at most a full table of jobs, then asks for another
  drain. A job that posts another job therefore cannot keep esp-mqtt from
  its own work.

`esp32_tool_server` always runs `tick()` through `run_tick()`. With
`MCP_EXAMPLE_PEER_DEVICE` set it also posts a `call_tool()` to that peer
at a fixed interval. Its `sdkconfig.defaults` sets
`CONFIG_MQTT_USE_CUSTOM_CONFIG=y`, `CONFIG_MQTT_EVENT_QUEUE_SIZE=2` and
`CONFIG_MQTT_POLL_READ_TIMEOUT_MS=100`.

### Hosted: `mcp::port::paho::Inbox`

- `handler()` returns a message handler that only queues. `on_connected()`
  and `on_disconnected()` queue a connection change. Paho's threads call
  these.
- `drain(deliver)` runs on the application's thread. It passes each
  message to `deliver` and each connection change to
  `ConnectionManager`, in arrival order.
- `wait(timeout)` blocks until something is queued, so a run loop sleeps
  for exactly what `tick()` returned and wakes as soon as a reply arrives.
- The queue is bounded (1,024 events by default). A message that does not
  fit is dropped and counted in `dropped()`. A connection change is never
  dropped.

Both hosted examples use it, including `echo_server`, which only serves.

### Paho reconnect

`ConnectSettings::automatic_reconnect` is on by default, with a retry
interval that doubles from 1 s to 30 s. Paho's connected handler queues
`Inbox::on_connected()`, and `ConnectionManager` then restores the
subscriptions and retained documents (ADR-0029).

## Alternatives considered

- **One core abstraction for both platforms**, such as an `IExecutor`
  port. The hand-offs point in opposite directions, so the interface
  would have two unrelated halves, and a server-only device would carry a
  port it never uses.
- **A lock in the core.** It deadlocks against esp-mqtt's `api_lock`
  (ADR-0031).
- **One esp-mqtt event per job.** The table then lives in esp-mqtt's
  queue, so the queue size has to match the job count, and a full queue
  blocks esp-mqtt's own events again.
- **Allocate each job on the heap and pass its pointer in the event.**
  It needs no table, but it allocates on every call, which the embedded
  profile avoids everywhere else (ADR-0020).
- **A second ESP32 example for a calling device.** It would repeat about
  150 lines of WiFi and broker setup to show twenty lines of difference.
- **Keep `echo_server` on Paho's thread.** It worked while nothing
  reconnected. With automatic reconnect, `on_connected()` and message
  delivery can come from different Paho threads.

## Consequences

- An ESP32 can serve tools and call other devices in the same boot.
  Measured on an ESP32-S2 over WiFi against Mosquitto on the LAN, with
  `echo_server` on a PC as the peer. For about 5 minutes the device
  answered a closed-loop client at about 16 requests per second while
  calling the peer every 2 s:
  - 922 requests answered, none wrong and none lost; median 63 ms.
  - 43 of 43 peer calls answered; median 90 ms from `post()` to the
    reply, including the hand-off to the esp-mqtt task (60 to 695 ms).
  - Free heap about 41.7 KB while running, lowest 31.1 KB. Stack never
    used: 3,588 B on the esp-mqtt task and 2,488 B on the main task.

  A one-hour run on the same firmware followed, without the serial log,
  so it has no heap figures. The device answered 56,203 of 56,211
  requests, with none wrong and a median of 62 ms, while calling the
  peer every 2 s. The broker was restarted after 20 and 40 minutes, and
  all 8 timeouts fell within a few seconds of those restarts; the device
  recovered from both by itself.
- **A posted job waits for the esp-mqtt task to stop waiting on the
  socket.** That is up to `CONFIG_MQTT_POLL_READ_TIMEOUT_MS` while
  connected (1 s by default, 100 ms in the example), and as long as a
  connection attempt while the broker is unreachable.
- **A job must not wait for an MQTT reply.** The reply arrives on the
  same task. Jobs start a call and return; the callback gets the result.
- `MessageTask` is 416 bytes with the default four slots. Each extra
  slot is about 72 bytes.
- `MessageTask` builds only under ESP-IDF, so it has no host test. The
  hardware run above is its test.
- `Inbox` copies each message once. On a hosted machine that is not
  measurable; it is the reason the same pattern is not used on the ESP32
  (ADR-0031).
- The `ITransport` implementations stay at their size: the helpers are
  separate classes, so the 150-line guideline for a port still measures
  what it was meant to (ADR-0002).
- The rule of ADR-0031 is unchanged. An application that uses neither
  helper must still follow it by hand.
