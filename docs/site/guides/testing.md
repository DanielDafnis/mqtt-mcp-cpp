# Testing

```sh
cmake -B build -DCMAKE_BUILD_TYPE=Debug
cmake --build build -j
ctest --test-dir build --output-on-failure
```

## The suites

| Suite | `ctest -L` | Needs | What it checks |
| --- | --- | --- | --- |
| Unit | `unit` | nothing | Every core module against an in-memory transport and a fake broker |
| Conformance | `conformance` | nothing | The MQTT binding, item by item |
| Paho | `paho` | nothing | The Paho port's inbox and connect options |
| Package | `package` | nothing | Installs the library, then builds a consumer with `find_package` and with pkg-config |
| Integration | `integration` | a broker | Real round trips, broker restarts, duplicates and oversized messages |
| Fuzz corpora | `fuzz` | Clang | Replays the saved fuzzer inputs |

The same suites run under the embedded profile, with each JSON backend, under
ASan and UBSan, and with Clang. CI also builds the core for `arm-none-eabi`
and the ESP32 examples with ESP-IDF.

## Conformance

The [MQTT binding](../docs/architecture/mqtt-binding.md) ends with a
checklist. Each item that software can check has a test that cites it:

```cpp
MCP_CONFORM("B4.2", reply.correlation_data == request.correlation_data);
```

The `conformance_coverage` test fails if an item that is not marked exempt has
no such check.

```{meter-list} Binding checklist coverage
:unit: items
Tested | 54 | 75 | cited by an MCP_CONFORM check
Exempt | 21 | 75 | broker and deployment rules, and the optional cancellation section
```

## Integration tests

```sh
docker run -d -p 1883:1883 -v "$PWD/tests/integration/mosquitto.conf:/mosquitto/config/mosquitto.conf:ro" \
    eclipse-mosquitto:2
cmake -B build -DMCP_BUILD_INTEGRATION_TESTS=ON
cmake --build build -j
MCP_TEST_BROKER=tcp://localhost:1883 ctest --test-dir build -L integration --output-on-failure
```

## Fuzzing

Two libFuzzer targets cover the code every inbound message reaches:
`fuzz_jsonrpc_parse` (the parser, with a round-trip check) and
`fuzz_node_route` (a whole node handling an arbitrary message).

```sh
CC=clang CXX=clang++ cmake -B build-fuzz -DMCP_BUILD_FUZZERS=ON -DMCP_BUILD_TESTS=OFF -DMCP_BUILD_PORT_PAHO=OFF
cmake --build build-fuzz -j
./build-fuzz/tests/fuzz_node_route -max_total_time=60 tests/fuzz/corpus/node_route
```

Add `-DMCP_JSON_BACKEND=arduinojson` to fuzz the embedded backend.

## Sanitizers and warnings

```sh
cmake -B build-asan -DMCP_ENABLE_SANITIZERS=ON -DMCP_WARNINGS_AS_ERRORS=ON
```

## On hardware

`examples/esp32_ram_probe` runs the memory checks on a board without a
network. `examples/esp32_tool_server` logs free heap, the largest free block
and each task's unused stack once a minute, which is what the soak runs in
[Measured on an ESP32-S2](../reference/measurements.md) recorded.

## The hard rules

`.github/ci/hard-rules.sh` checks the rules a script can see: SPDX headers, no
JSON or MQTT library named under `include/`, no exceptions or RTTI in the
core, no new error codes in the reserved range, and one version across the
packaging files. CI runs it, and so can you.
