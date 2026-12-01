# ADR-0020: Take the ArduinoJson backend's state from fixed pools

- **Status:** Accepted
- **Date:** 2026-11-04
- **Related:** `src/json/value_arduinojson.cpp`, `include/mcp/json/value.hpp`

## Context

Each `json::Value` owns its own document (ADR-0003). With ArduinoJson,
each document allocates its state and memory blocks from the heap, so
building and dropping values on every request fragments the heap on a
microcontroller.

## Decision

The ArduinoJson backend takes `Value::Impl` objects from a fixed pool of
`MCP_JSON_VALUE_POOL` slots. It takes each document's 512-byte arena
chunks from a pool of `MCP_JSON_CHUNK_POOL` chunks. Each pool is a static
array whose slots are claimed through an atomic bitmap, so any thread can
allocate and free. ArduinoJson's own slot pools are cut to 16 entries.

When a pool is full, allocation falls back to the heap and the fallback is
counted. `json::pool_stats()` reports current use, peak use and the number
of fallbacks, so a device can size the pools from real traffic. The
nlohmann backend has no pools and reports zeros.

## Alternatives considered

- **Fail when a pool is full.** Running out of JSON memory mid-request
  would drop the request. Falling back and counting keeps it working while
  showing that the pool is too small.
- **One shared document per request.** This needs a different
  `json::Value` API.

## Consequences

- With pools sized from `pool_stats()`, the JSON layer does no heap
  allocation after start-up.
- Pool memory is reserved statically, even when idle.
- Deep copies still use a chunk each. The example's traffic peaks at
  about 24 chunks.
