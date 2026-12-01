# ADR-0035: Keep discovery documents on the broker until they are replaced or cleared

- **Status:** Accepted
- **Date:** 2026-11-17
- **Related:** ADR-0014, ADR-0029, ADR-0030, ADR-0031,
  `src/node/capability.cpp`, `examples/mesh_janitor/`,
  `docs/architecture/mqtt-binding.md` (B5.10, B5.20, B8.10)

## Context

ADR-0014 publishes a device's capability and catalogue documents as
retained messages, so a peer learns what a device offers by subscribing,
with no request. Binding item B5.10 also set each document's MQTT message
expiry to its `ttlMs`, 60 seconds by default.

Nothing republished a document before it expired. A node publishes its
documents when it starts, when it reconnects and when its catalogue
changes. So about a minute after a device connected, the broker deleted
its documents. A peer that arrived later found the device's presence and
none of its tools. This was measured with `echo_server` (documents present
at 3 s, gone at 65 s) and on an ESP32-S2 that had been up for 96 minutes.
ADR-0014 already listed it as a known gap.

Two things pull against each other. A document should be there for as long
as the device might be called, including while a battery device sleeps.
But a device that is removed for good should not leave its documents on
the broker for ever.

## Decision

- **Documents carry no message expiry.** `retained_result_publish()` no
  longer sets one. A document stays until its device replaces it, on a
  reconnect or a catalogue change, or until something clears it. `ttlMs`
  stays in the payload, since the document is the same result a live
  request returns; for a retained document it is only a hint for a reader
  that is not subscribed.
- **Presence says whether a device is alive.** That was already true: the
  Last Will clears a device's presence when it drops off. The catalogue
  documents say what the device offers, which does not change because the
  device is asleep.
- **Stale documents are cleared from beside the broker, not by devices.**
  `examples/mesh_janitor` is a small program meant to run on the broker's
  machine. It watches the discovery topics and clears the capability and
  catalogue documents of a device whose presence has been absent for a
  grace period (one day by default). When it is stopped cleanly it clears
  the documents of every device that is offline at that moment. It never
  touches a device that is online. Binding item B5.20 states these rules,
  so another implementation's cleaner behaves the same way.
- **The binding becomes 1.2.0.** B5.10 and B8.10 change, and B5.20 is new.

## Alternatives considered

- **Keep the expiry and republish before it runs out.** A dead device's
  documents would then vanish on their own. But the refresh has to run
  from `tick()`, so every device would need a `tick()` loop, including one
  that only serves tools. On ESP32 that makes `MessageTask` and its two
  esp-mqtt settings mandatory (ADR-0033), and the smallest example gets
  longer. Every device would also send its whole catalogue every 30
  seconds for ever.
- **A much longer expiry, such as a day.** This is the same defect with a
  longer fuse: a device that stays connected for more than a day loses its
  documents.
- **Have each device clear its own documents on a clean shutdown.** It
  does nothing for the case that matters, a device that loses power, and a
  sleeping device would erase the catalogue its callers need.
- **Put the cleaner in the core.** A cleaner keeps a table of devices,
  which is exactly the per-peer state the core must not hold. It belongs
  in a program that runs once per broker.

## Consequences

- A peer that subscribes at any time sees every device's documents.
- A device that only serves tools still needs no `tick()` and no
  `MessageTask`.
- A deployment that never runs a cleaner accumulates the documents of
  devices that were removed. They are small, a reader can tell the device
  is offline from its missing presence, and a broker without persistence
  (Mosquitto's default) drops them all when it restarts.
- The cleaner needs publish rights on other devices' discovery topics, so
  it is a privileged client under a broker ACL.
- One race remains: a clear published at the instant a device reconnects
  can land after the device's new documents. The device's next reconnect
  or catalogue change repairs it.
- Reversing this means restoring the expiry and adding the refresh
  described above; the wire format of the documents themselves is
  unchanged.
