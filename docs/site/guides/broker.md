# Brokers and security

## Choosing and configuring a broker

Any MQTT 5 broker works. The tests and measurements use Mosquitto 2. Two
settings matter.

**Turn Nagle's algorithm off.** Mosquitto leaves it on by default. Combined
with the delayed ACK of a microcontroller's TCP stack, it adds about 190 ms to
every request:

```text
# mosquitto.conf
set_tcp_nodelay true
```

```{bar-chart} Median time for one tool call
:unit: ms
:subtitle: ESP32-S2 over WiFi, Mosquitto 2 on the same LAN
:emphasis: 2
Mosquitto default | 252
set_tcp_nodelay true | 64
```

**If you set `max_packet_size`,** tell the ESP32 port with
`set_broker_maximum_packet_size()`, since esp-mqtt does not report the
broker's limit. The Paho port reads it from the connection. A publish larger
than the limit is then refused locally instead of making the broker drop the
connection.

**Retained documents and the janitor.** A device's capability and catalogue
documents have no expiry, so the broker keeps them while the device sleeps
or is switched off. To remove those of devices that are gone for good, run
`mesh_janitor` on the broker's machine:

```sh
./build/examples/mesh_janitor            # clear after one day offline
./build/examples/mesh_janitor 3600       # clear after one hour offline
```

It clears a device's documents once its presence has been absent for that
long, and those of every offline device when it is stopped with Ctrl+C. It
never touches a device that is online. Under a broker ACL it needs publish
rights on every device's `capability`, `tools`, `resources` and `prompts`
topics. A broker without persistence, which is Mosquitto's default, also
drops every retained message when it restarts; devices publish theirs again
when they reconnect.

`tests/integration/mosquitto.conf` in the repository is a working
configuration for testing.

MQTT 3.1.1 brokers work in `TopicPair` mode, without message expiry or the
broker's packet limit.

## What the library does and does not protect

The library adds **no authentication of its own**. MCP 2026-07-28 is
stateless, so there is no handshake in which to authenticate, and messages
are not signed.

- A **device id is an address**, not an identity. Anyone the broker allows to
  publish on `mcp/sensor7/...` can act as `sensor7`.
- The name and version a device reports about itself are **unverified**.
- The reply cache prevents accidental duplicates. It is not replay
  protection.

Everything therefore rests on the broker.

```{mermaid} Authorization lives in the broker's access rules.
flowchart LR
    D1["Device sensor7<br/>authenticated to the broker"] -->|"TLS"| B(("Broker<br/>per-device ACL"))
    D2["Device pc"] -->|"TLS"| B
    X["Unknown client"] -.->|"refused"| B
    B --> R1["sensor7 may publish only under<br/>mcp/sensor7/# and to reply topics"]
```

## Deploying outside a trusted LAN

1. **Use TLS** (`mqtts://`, `ssl://`) and verify the broker's certificate.
   TLS is configured on the MQTT client by your application; the library
   never sees it.
2. **Authenticate every device** to the broker, with a password or a client
   certificate.
3. **Give each device its own access rules.** A device should be able to
   publish only on its own `mcp/<its id>/...` topics and on other devices'
   request and response topics as its role needs, and to subscribe only to its
   own request and response filters plus the discovery filters
   (`mcp/+/presence`, `mcp/+/capability`, `mcp/+/tools`, ...).
4. **Treat tool arguments as untrusted input** in your handlers, as you would
   an HTTP request body.

A plain, anonymous `tcp://` connection is for development on a network you
control.

The full trust model, and how to report a vulnerability, are in
[SECURITY](../SECURITY.md). The normative rules are §9 of the
[MQTT binding](../docs/architecture/mqtt-binding.md).

## What is already hardened

- Every inbound size is bounded: payloads, topics, user properties.
- Malformed JSON, unknown methods and wrong argument types are rejected
  before any handler runs.
- Request ids are random, so a reply cannot be forged by guessing a counter.
- Two fuzzers exercise the parser and the whole request path, and run in CI.
