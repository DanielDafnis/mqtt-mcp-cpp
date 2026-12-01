# ADR-0007: Mint request ids at random from an injectable `IRandom`

- **Status:** Accepted
- **Date:** 2026-11-04
- **Related:** `include/mcp/transport/random.hpp`, `src/transport/correlator.cpp`, `SECURITY.md`

## Context

The JSON-RPC id is the only thing tying a reply to its request (ADR-0006).
With sequential ids, any peer allowed to publish to a device's reply topic
can guess an in-flight id and forge a reply. Ids also travel to peers that
may parse numbers as doubles (JavaScript), which lose precision above
2^53.

## Decision

`RequestCorrelator::mint_id()` draws each id from `transport::IRandom`,
masks it to 53 bits, and steps past any id that is still pending. Ids are
always integers.

Applications can inject a hardware RNG. Without one, the correlator uses
`SplitMix64Random`, seeded with `seed_from(clock tick, device id)` so
that devices flashed with the same image produce different sequences.

## Alternatives considered

- **A sequential counter.** Trivially guessable, and the counter repeats
  after a reboot.
- **UUID string ids.** Larger on the wire and in every pending-table key,
  for no gain over 53 random bits.

## Consequences

- Blind forgery becomes expensive. A peer that can observe traffic still
  sees the ids, so this is defence in depth; broker ACLs and TLS remain
  the real control.
- SplitMix64 is not cryptographic. Devices with a hardware RNG should
  inject it.
- The 53-bit limit has not been tested against a real JavaScript peer.
