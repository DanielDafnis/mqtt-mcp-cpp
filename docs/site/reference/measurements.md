# Measured on an ESP32-S2

Everything here was measured on one board: an ESP32-S2 with 4 MB of flash and
**no external RAM**, on 2.4 GHz WiFi, talking to Mosquitto 2 on the same LAN.
The firmware is `examples/esp32_tool_server` (and `examples/esp32_ram_probe`
for the runs without a network), built with ESP-IDF 5.3 and 5.5.

These are results from one board and one network. They show what the library
does on a small chip; they are not a guarantee for yours.

## An 18-hour run

A PC sent requests continuously, at about four per second, rotating through
50 caller identities. The mix was mostly tool calls, plus `tools/list`,
`server/discover`, unknown methods and malformed JSON. The broker was
restarted every hour.

```{stat-tiles}
254,102 | Requests sent |
0 | Wrong replies | also none to malformed JSON
99.81% | Answered in time | 3 s deadline
17 of 17 | Broker restarts recovered | documents back in about 16 s
0 | Crashes or WiFi drops | 17 h 44 min in one boot
None | Heap leak or fragmentation | free heap flat over the run
```

Free heap moved within a few kilobytes and kept returning to the same level.
The largest free block was back at its maximum at the end, which is the sign
that the heap did not fragment.

Of the 476 requests that were not answered in time, 89 fell within 30 seconds
of a broker restart. Most of the rest were replies that arrived just after
the 3-second deadline, in short bursts; WiFi power saving is the likely cause
and is not confirmed.

A later one-hour run had the board also **calling** a tool on the PC every two
seconds while serving: 56,203 of 56,211 requests were answered, none wrong,
and all 8 timeouts fell within seconds of a broker restart.

## Latency

One setting on the broker decides most of the latency. Mosquitto leaves
Nagle's algorithm on by default, and together with the delayed ACK of the
board's TCP stack it adds about 190 ms to every request.

```{bar-chart} Median time for one tool call
:unit: ms
:subtitle: Closed loop, one request at a time. Lower is better.
:emphasis: 2
Mosquitto default | 252
set_tcp_nodelay true | 64
```

```{bar-chart} Tool calls per second
:unit: per second
:subtitle: The same two runs. Higher is better.
:emphasis: 2
Mosquitto default | 4
set_tcp_nodelay true | 12
```

Without a network, the request path itself takes 11 to 21 ms on the board.

## Flash and static RAM

The library is a small part of the image; most of the rest is ESP-IDF's WiFi,
TCP/IP and TLS code.

```{meter-list} The library's share of the esp32_tool_server image
:unit: KB
:subtitle: From idf.py size, ESP-IDF 5.5, ESP32-S2
Flash | 68 | 878 | code and constants
Static RAM | 21 | 124 | mostly the fixed JSON pools
```

## Heap

The chip has about 103 KB of heap free once the library's objects exist.
Starting WiFi takes 44 KB of that. With the broker connection up, about 48 KB
stays free.

```{bar-chart} Free heap at each stage
:unit: KB
:subtitle: ESP32-S2, no external RAM
After the library's objects are created | 103
WiFi driver started | 59
Connected to WiFi and the broker, serving | 48
Lowest moment in 18 hours | 27
```

The last row is the one to plan with: the deepest momentary dip left about
27 KB, and that is the real headroom for tool handlers.

The library's long-lived objects, created once at startup:

```{bar-chart} Size of the long-lived objects
:unit: KB
:subtitle: ESP-IDF default limits
McpNode | 37.2
ConnectionManager | 7.6
EspMqttTransport | 4.9
```

A request allocates nothing: the count of heap allocations per 100 requests
was zero for every kind of request, and free heap was identical after 50
caller identities, a restart and a wake from deep sleep.

## Stacks

Requests are parsed and tools run on the esp-mqtt task, so that task's stack
has to hold the whole request path.

```{meter-list} Stack used at the worst moment
:unit: KB
:subtitle: Both stacks were 16,384 bytes in the 18-hour run
esp-mqtt task | 12.8 | 16.4 | where requests are handled
Main task | 15.5 | 16.4 | startup, while tools are registered
```

The main task's margin was too thin in that run. Building a tool and its
schema has since been changed to use less stack, and the examples now set a
14 KB main stack, which leaves about 2.5 KB spare.

## What has not been measured

- A run longer than 18 hours, and more than 50 caller identities.
- Induced WiFi loss and DNS failure.
- Other chips. The ESP32 target builds in CI but the numbers above are all
  from the S2.
