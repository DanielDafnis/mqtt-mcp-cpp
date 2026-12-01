# mqtt-mcp-cpp

A C++17 implementation of the Model Context Protocol (MCP) over MQTT 5, built
to run on both desktop/SBC machines and network-capable microcontrollers
(ESP32, STM32 with lwIP, RP2040 W, ...). Its purpose is a device mesh where
peers exchange tool calls through a shared broker. Apache-2.0.

No existing MCP implementation is a dependency or a source to copy from. Generic
infrastructure (an MQTT client, a JSON library, an RTOS network stack) is fine.

## Architecture

1. **Core layer** (`include/mcp/`, `src/` outside `src/port/`): JSON-RPC/MCP
   parsing, validation, dispatch and MQTT request/response correlation. Pure
   C++, callback-driven, independent of any MQTT or JSON library.
2. **Porting layer** (`src/port/<name>/`): one thin `ITransport`
   implementation per MQTT client (Paho, ESP-IDF), about 150 lines. A port
   that grows past that means the interface is wrong.

The JSON backend is a compile-time choice behind `json::Value` (nlohmann by
default, ArduinoJson for embedded). `MCP_PROFILE_EMBEDDED` switches the
`mcp::String`/`Vector`/`Map`/`Function` aliases in `include/mcp/config.hpp` to
the fixed-capacity types in `include/mcp/detail/`.

## Hard rules

- Nothing under `include/` names a JSON or MQTT library (`nlohmann`,
  `ArduinoJson`, `paho`, `mosquitto`, `esp-mqtt`, ...). Only a port's own
  header may.
- No `throw`, `dynamic_cast` or `typeid` in core code.
- No per-peer state: MCP 2026-07-28 is stateless.
- Error codes `-32000`..`-32099` are off limits for new codes. Local failures
  (timeouts, transport errors) are `LocalFailure`, not JSON-RPC errors.
- Public API under `include/` gets a Javadoc-style Doxygen block: a one-line
  description, then one single-line `@param` per parameter and `@return`.
  Trivial accessors and fields may use `/// ...`. `.cpp` files and private
  members get none.
- Other comments are plain `//`, at most 3 lines, and never mention ADRs, PRs,
  phases, sessions or dates.
- New source files start with `// SPDX-License-Identifier: Apache-2.0`.
- `.github/ci/hard-rules.sh` checks the rules a script can see; CI runs it,
  and so can you.

## Workflow

- Read the relevant spec section before implementing a feature: MCP
  [2026-07-28](https://modelcontextprotocol.io/specification/2026-07-28),
  [JSON-RPC 2.0](https://www.jsonrpc.org/specification),
  [MQTT 5.0](https://docs.oasis-open.org/mqtt/mqtt/v5.0/mqtt-v5.0.html).
- Never commit to `main`. Work on a branch and merge through a PR that closes
  an issue (`Closes #N`).
- Write an ADR ([docs/adr/](docs/adr/)) for decisions that are hard to
  reverse, change the wire format or change a public header.

## Where things are

- [docs/architecture/mqtt-binding.md](docs/architecture/mqtt-binding.md): the
  normative MCP-over-MQTT binding. `tests/conformance/` checks it, one file
  per section, each check citing its item with `MCP_CONFORM("Bx.y", ...)`.
- [docs/adr/](docs/adr/): decision records.

## Out of scope

OAuth/auth, SSE/HTTP, tasks, completion, pagination, progress, wire-level
cancellation (specified in the binding's §7, not implemented), elicitation /
multi round-trip requests, bare-metal MCUs with no network stack, CoAP. Roots,
Sampling and Logging are deprecated upstream and permanently out.
