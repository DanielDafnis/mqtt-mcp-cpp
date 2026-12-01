# Limits

Every container in the library has a fixed upper bound, set at compile time.
Going past a limit is refused and reported; nothing is truncated and nothing
allocates beyond it.

On a host the defaults are generous. On ESP-IDF they are sized for a small
device and changed in `idf.py menuconfig`. A blank ESP-IDF default means the
option keeps the host value there.

<!-- LIMITS -->

## Changing a limit

**CMake.** Pass the limits in `MCP_CONFIG_DEFINITIONS`:

```sh
cmake -B build -DMCP_CONFIG_DEFINITIONS="MCP_MAX_PAYLOAD_BYTES=4096;MCP_MAX_TOOLS=8"
```

They become public compile definitions of `mcp::core`, so everything that
links the library, including your application, is compiled with the same
values. Do not set them with `-D` in `CMAKE_CXX_FLAGS`: the library and the
application could then disagree about type layouts.

**ESP-IDF.** Change them under **mqtt-mcp-cpp** in `idf.py menuconfig`, or in
`sdkconfig.defaults` as `CONFIG_MCP_MAX_TOOLS=8`.

## Which limits cost memory

In the embedded profile a limit is a reservation, not a ceiling: the memory is
set aside whether or not it is used. The ones that matter most:

- **`MCP_MAX_PAYLOAD_BYTES`** sizes every message buffer.
- **`MCP_MAX_TOOLS` × (`MCP_MAX_TOPIC_LEN` + `MCP_MAX_DESCRIPTION_LEN`)** sizes
  the tool registry.
- **`MCP_DEDUP_WINDOW_BYTES`** and **`MCP_CONNECT_PUBLISH_BYTES`** are two
  fixed buffers: the cache of recent replies, and the retained documents
  republished after a reconnect.
- **`MCP_JSON_VALUE_POOL`** and **`MCP_JSON_CHUNK_POOL`** size the ArduinoJson
  backend's pools. `mcp::json::pool_stats()` reports their peak use, for
  trimming them on a real device.

With the ESP-IDF defaults an `McpNode` is about 37 KB.
