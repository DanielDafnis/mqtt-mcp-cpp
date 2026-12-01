# ADR-0034: Ship a static library whose configuration travels with it

- **Status:** Accepted
- **Date:** 2026-11-14
- **Related:** ADR-0004, ADR-0016, ADR-0022, `CMakeLists.txt`, `include/mcp/version.hpp`,
  `cmake/mqtt-mcp-cpp.pc.in`, `idf_component.yml`, `tests/package/`, `tests/check_package.cmake`

## Context

ADR-0022 made the library installable with CMake and usable as an ESP-IDF
component. Before other people depend on it, four questions were still
open:

- **Shared or static, and what is promised about the ABI.** Nearly every
  public type changes layout with the build: `MCP_PROFILE_EMBEDDED`
  swaps every container for a fixed-capacity one, and each `MCP_MAX_*`
  limit sets a buffer size inside `McpNode`, `Payload` and the registries.
  `MCP_ENABLE_RESOURCES` and `MCP_ENABLE_PROMPTS` add members.
- **How the build's configuration reaches the application.** The profile
  and the feature flags were exported as `PUBLIC` definitions, but a limit
  could only be changed with `-D` in `CMAKE_CXX_FLAGS`, which is not
  exported. An application built against those headers without the same
  `-D` would see different type layouts from the library: a silent ODR
  violation.
- **Where the version is stated.** `project()` and `idf_component.yml`
  each held one, and nothing in C++ could see it.
- **Other build systems.** There was no pkg-config file, and the ESP-IDF
  manifest had no license or file list, so a packed component carried
  the whole repository, including local files.

## Decision

- **Static libraries only, and no ABI promise before 1.0.** `mcp_core`
  and `mcp_port_paho` are static. A configured build is effectively a
  different library, so a shared library would need one ABI per
  configuration. The API promise is the one the CMake package already
  makes with `SameMinorVersion`: before 1.0 a minor version may break the
  API, and a patch version never does.
- **`MCP_CONFIG_DEFINITIONS` carries the limits.** It is a CMake list
  such as `MCP_MAX_PAYLOAD_BYTES=4096;MCP_MAX_TOOLS=8`. Each entry is
  checked for the `MCP_NAME=number` shape and added as a `PUBLIC`
  definition of `mcp_core`, so the exported target and the pkg-config
  file carry it to every consumer. ESP-IDF already does this from
  Kconfig.
- **One version, in `include/mcp/version.hpp`.** CMake reads it before
  `project()`. `mcp::version()` returns the library's own copy, so an
  application can detect headers and a library from different releases.
  The CI hard-rules script fails if `idf_component.yml` disagrees.
- **pkg-config for the core.** `mqtt-mcp-cpp.pc` is installed with paths
  relative to itself, so any `--prefix` works, and its `Cflags` carry the
  same definitions as the CMake target. The Paho port is described to
  CMake only, because Paho's own dependencies are.
- **The license files are installed** under `share/doc/mqtt-mcp-cpp`.
- **The ESP-IDF component states its license and what it ships.** It
  excludes tests, docs, CI, the Paho port, the host examples and local
  files such as `.claude/` and `sdkconfig`.
- **`tests/check_package.cmake` proves it.** The `package_consumer` test
  installs the build into a scratch prefix, then builds and runs
  `tests/package` against it with `find_package()` and again with
  pkg-config. It also checks that the library and headers report the
  same version.

## Alternatives considered

- **A shared library with a stable ABI.** It would need opaque types or
  one ABI per configuration. Both cost RAM and code on the devices this
  library exists for, and neither is worth it before 1.0.
- **A generated `mcp/build_config.hpp` instead of compile definitions.**
  It would make an installed tree self-describing without a build system.
  But the ESP-IDF build cannot generate files into `include/`, so the
  two would diverge. Definitions work for CMake, pkg-config and Kconfig.
- **Keep reading the limits from `CMAKE_CXX_FLAGS`.** That is the silent
  mismatch this decision exists to remove.
- **Version in `project()` only, with a generated header.** The ESP-IDF
  build would then have no header to include.

## Consequences

- An application that links the installed package gets the library's
  profile, features and limits whether it asks for them or not.
- Overriding a limit with `-D` in `CMAKE_CXX_FLAGS` still compiles, but
  it is unsupported; the README points to `MCP_CONFIG_DEFINITIONS`.
- Releasing means changing one header and `idf_component.yml`, and CI
  fails until both agree.
- vcpkg and Conan recipes, a PlatformIO manifest and registry publishing
  remain Phase 5's M11. Each can reuse `MCP_CONFIG_DEFINITIONS` and the
  installed CMake package.
- Moving to a shared library later is additive: a new option with its
  own ABI policy, which this decision does not rule out.
