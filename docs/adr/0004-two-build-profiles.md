# ADR-0004: Build under a hosted or an embedded profile, with every container bounded

- **Status:** Accepted
- **Date:** 2026-11-04
- **Related:** `include/mcp/config.hpp`, `include/mcp/detail/`, `Kconfig`, `CMakeLists.txt`

## Context

On a microcontroller, heap allocation after start-up leads to
fragmentation, and exceptions and RTTI cost flash. On a PC, fixed limits
are an unnecessary burden. The library also parses untrusted network
input, so no container may grow without bound in either environment.

## Decision

The project is C++17 and builds under one of two profiles:

- **Hosted (default).** `mcp::String`, `Payload`, `Text`, `ResourceText`,
  `Vector`, `Map` and `Function` alias `std::string`, `std::vector`,
  `std::unordered_map` and `std::function`.
- **Embedded (`MCP_PROFILE_EMBEDDED`).** The same aliases switch to
  fixed-capacity types in `include/mcp/detail/`: `static_string`,
  `static_vector`, `static_map` and `inplace_function`. The core compiles
  with `-fno-exceptions -fno-rtti` and does no heap allocation after
  initialisation.

Every public header uses the aliases, never the standard types directly.
Every container's bound is a macro in `config.hpp` (`MCP_MAX_PAYLOAD_BYTES`,
`MCP_MAX_TOPIC_LEN`, `MCP_MAX_TOOLS`, `MCP_MAX_PENDING_REQUESTS`, ...). The
macros can be overridden with `-D`, or through menuconfig in the ESP-IDF
component (`Kconfig`). Hosted builds enforce the same bounds at the API
boundary, so behaviour matches.

Core code never uses `throw`, `dynamic_cast` or `typeid`.

## Alternatives considered

- **Custom allocators or `std::pmr`.** They are missing or stubbed on some
  embedded toolchains, and they bound allocation rather than remove it.
- **Fixed-capacity types everywhere.** The limits would burden PC users
  for no benefit.
- **A newer C++ standard.** Embedded toolchains (ESP-IDF, arm-none-eabi)
  do not support it reliably yet.

## Consequences

- The same source builds for both. Tests run under both profiles on the
  host.
- Under the embedded profile, every `static_string` reserves its full
  capacity, so limits drive RAM use directly. They must be tuned per
  device.
- Overflow is reported, not thrown: `static_string::overflowed()`, `false`
  returns, or an error reply (ADR-0019).
