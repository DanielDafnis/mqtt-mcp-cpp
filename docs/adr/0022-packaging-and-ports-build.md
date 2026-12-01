# ADR-0022: Build the Paho port by default, and ship as a CMake package and an ESP-IDF component

- **Status:** Accepted
- **Date:** 2026-11-04
- **Related:** `CMakeLists.txt`, `cmake/mqtt-mcp-cppConfig.cmake.in`, `idf_component.yml`, `Kconfig`

## Context

A Linux user expects `cmake --build` to produce something that talks to a
broker. Paho MQTT C++ is often not installed. ESP-IDF projects use their
own component system and configure through menuconfig.

## Decision

- **Native builds** build `mcp::core` and `mcp::port::paho`. `MCP_PAHO`
  picks the Paho source: `AUTO` (installed copy, else download v1.5.3 with
  FetchContent, with TLS when OpenSSL is found), `SYSTEM`, or `BUNDLED`.
  Cross builds and embedded-profile builds turn the Paho port off.
- **JSON libraries** come through FetchContent at configure time and are
  never vendored.
- **Install:** `cmake --install` exports `mcp::core` (and
  `mcp::port::paho` when built) for `find_package(mqtt-mcp-cpp)` with
  `SameMinorVersion` compatibility. FetchContent use also works.
- **ESP-IDF:** the repository root is an ESP-IDF component. It always uses
  the embedded profile, ArduinoJson and the esp-mqtt port. Every
  `CONFIG_MCP_*` value from `Kconfig` becomes the matching `MCP_*` define,
  set PUBLIC so code using the component sees the same limits.

## Alternatives considered

- **Require an installed Paho.** The first build fails for most users.
- **Vendor the dependencies.** This bloats the repository and makes
  license tracking harder.

## Consequences

- The first configure without Paho installed needs network access.
- The ESP-IDF branch of `CMakeLists.txt` repeats the core's source list,
  and the two must be kept in sync by hand.
