# Third-party notices

Dependencies fetched at CMake configure time (via `FetchContent`) or by the
ESP-IDF component manager, never vendored into this repository. None of them
is an MCP protocol implementation — see [AGENTS.md](AGENTS.md) for that rule.
This list is updated whenever a dependency is added.

| Dependency | Version | License | When it is used |
| --- | --- | --- | --- |
| [nlohmann/json](https://github.com/nlohmann/json) | v3.11.3 | MIT | Always fetched on CMake builds; compiled in with the default JSON backend (`src/json/value_nlohmann.cpp`). |
| [ArduinoJson](https://github.com/bblanchon/ArduinoJson) | v7.4.3 (CMake), ^7.4.2 (ESP-IDF) | MIT | `-DMCP_JSON_BACKEND=arduinojson`, and always on ESP-IDF builds (`src/json/value_arduinojson.cpp`). |
| [Eclipse Paho MQTT C++](https://github.com/eclipse-paho/paho.mqtt.cpp) | v1.5.3 (`MCP_PAHO_GIT_TAG`) | EPL-2.0 or EDL-1.0 (BSD-3-Clause) | The Paho port, when Paho is bundled (`MCP_PAHO=BUNDLED`, or `AUTO` with no installed Paho). Linked statically into binaries that use `mcp::port::paho`. |
| [Eclipse Paho MQTT C](https://github.com/eclipse-paho/paho.mqtt.c) | v1.3.14 (the submodule pinned by Paho MQTT C++ v1.5.3) | EPL-2.0 or EDL-1.0 (BSD-3-Clause) | Built together with the bundled Paho MQTT C++. |

An application that ships a binary built with the bundled Paho libraries
should carry their license notices; both projects allow choosing the
BSD-style EDL-1.0, which only requires keeping the copyright notice and
license text.
