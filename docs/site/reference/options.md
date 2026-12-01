# Build options

## CMake

| Option | Default | Effect |
| --- | --- | --- |
| `MCP_PROFILE_EMBEDDED` | `OFF` | Fixed-capacity containers, no exceptions, no RTTI |
| `MCP_JSON_BACKEND` | `nlohmann` | `arduinojson` selects the embedded JSON backend |
| `MCP_ENABLE_RESOURCES` | `ON` | Build `resources/*` support |
| `MCP_ENABLE_PROMPTS` | `ON` | Build `prompts/*` support |
| `MCP_CONFIG_DEFINITIONS` | empty | Limits to change, for example `MCP_MAX_PAYLOAD_BYTES=4096;MCP_MAX_TOOLS=8`. See [Limits](limits.md) |
| `MCP_BUILD_PORT_PAHO` | `ON` on a host, `OFF` when cross-compiling or embedded | Build the Eclipse Paho port |
| `MCP_PAHO` | `AUTO` | Where Paho comes from: `AUTO` (installed, otherwise downloaded), `SYSTEM` (must be installed) or `BUNDLED` (always downloaded) |
| `MCP_PAHO_GIT_TAG` | `v1.5.3` | The Paho MQTT C++ release downloaded when it is bundled |
| `MCP_PAHO_WITH_SSL` | `ON` if OpenSSL is found | Build the bundled Paho with TLS |
| `MCP_BUILD_TESTS` | `ON` | Build the tests |
| `MCP_BUILD_EXAMPLES` | `OFF` | Build `echo_server` and `tool_client` |
| `MCP_BUILD_INTEGRATION_TESTS` | `OFF` | Build the tests that need a broker (`MCP_TEST_BROKER`, default `tcp://localhost:1883`) |
| `MCP_BUILD_FUZZERS` | `OFF` | Build the libFuzzer targets (Clang) |
| `MCP_ENABLE_SANITIZERS` | `OFF` | ASan and UBSan |
| `MCP_WARNINGS_AS_ERRORS` | `OFF` | `-Werror` for the library |
| `MCP_INSTALL` | `ON` when this is the top-level project | Generate install rules |

## Targets

| Target | What it is |
| --- | --- |
| `mcp::core` | The core, a static library |
| `mcp::port::paho` | The Paho port, a static library |

Both carry the profile, the feature flags and the limits as public compile
definitions, so an application that links them is compiled with the same
settings as the library. The same definitions are in the pkg-config file.

## Version

`include/mcp/version.hpp` defines `MCP_VERSION_STRING` and the numeric parts.
`mcp::version()` returns the version the library was compiled as, so an
application can detect headers and a library from different releases.

Before 1.0 a minor version may change the API and a patch version never does.
The CMake package reflects that: `find_package(mqtt-mcp-cpp 0.1)` accepts any
0.1.x.

## ESP-IDF

The component has one menu, **mqtt-mcp-cpp**, in `idf.py menuconfig`:

| Option | Default | Effect |
| --- | --- | --- |
| `MCP_ESP_MQTT5` | on | Turns on esp-mqtt's MQTT 5 support, needed for `CorrelationMode::Mqtt5Properties` |
| `MCP_ENABLE_RESOURCES`, `MCP_ENABLE_PROMPTS` | on | Build resources and prompts support |
| every limit | see [Limits](limits.md) | The same limits as the CMake build, with defaults sized for a small device |

The component always builds the embedded profile with ArduinoJson.
