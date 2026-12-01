# ADR-0010: Drive timeouts from one `tick()` call that reports how long to wait

- **Status:** Accepted
- **Date:** 2026-11-04
- **Related:** `include/mcp/node/mcp_node.hpp`, `include/mcp/transport/clock.hpp`

## Context

Pending calls must time out even when no message arrives. The core has no
threads or timers of its own, and every platform has a different event
loop (a `while` loop with sleep, a FreeRTOS task, a Zephyr work queue).

## Decision

Time comes from an injected `transport::IClock` (`SteadyClock` by
default). The application calls `McpNode::tick()` (or `McpClient::tick()`)
from its run loop. `tick()` expires overdue calls with
`LocalFailure::Timeout` and returns the time until the next deadline,
rounded up, or `nullopt` when nothing is pending. The caller may sleep
that long.

`DedupWindow` prunes expired entries whenever it is accessed, so it needs
no tick.

## Alternatives considered

- **An internal timer thread.** There are no portable threads on bare
  RTOS targets, and it would fight the no-thread-safety design.
- **`tick()` with no return value.** The caller would have to poll at a
  fixed rate and waste power on battery devices.

## Consequences

- Any event loop can drive the core with one call.
- A call made from another thread does not wake a sleeping loop, so the
  examples cap the wait (20 ms in `tool_client`, 200 ms on ESP32).
