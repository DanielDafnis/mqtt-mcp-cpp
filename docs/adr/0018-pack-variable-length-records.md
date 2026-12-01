# ADR-0018: Pack variable-length records into fixed byte budgets

- **Status:** Accepted
- **Date:** 2026-11-04
- **Related:** `include/mcp/detail/record_ring.hpp`, `include/mcp/detail/record_list.hpp`, `include/mcp/transport/transport.hpp`

## Context

Three stores hold items whose sizes vary widely: cached replies
(ADR-0012), retained publishes kept for replay (ADR-0013), and a message's
MQTT 5 user properties. Under the embedded profile, a vector of
fixed-capacity strings reserves the largest possible size for every item.
At the default limits, that came to hundreds of kilobytes, more RAM than
an ESP32 has.

## Decision

Each store is a single fixed byte buffer, and each item takes only its own
bytes:

- `detail::record_ring<N>` holds key/value records oldest first and drops
  the oldest to make room. Used by `DedupWindow`
  (`MCP_DEDUP_WINDOW_BYTES`).
- `detail::record_list<N>` holds key/value records in insertion order and
  replaces a record in place by key. Used by `ConnectionManager`
  (`MCP_CONNECT_PUBLISH_BYTES`).
- `transport::UserProperties` packs each name and value followed by a NUL
  byte into `MCP_MAX_USER_PROPERTY_BYTES`, so ports can pass the views as
  C strings. `add()` refuses a property past either limit.

The budgets are sized in bytes, not entries. `static_assert`s require each
budget to hold at least one largest-size item.

## Alternatives considered

- **Fixed slots of the largest size.** This is the RAM cost described
  above.
- **Heap allocation per item.** This breaks the embedded profile's
  no-allocation rule and fragments the heap.

## Consequences

- Memory depends on the total bytes stored, not on the worst case per
  item.
- How many items fit depends on their sizes, so the capacity in entries
  is not a fixed number.
- The containers are custom code with their own tests.
