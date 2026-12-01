#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
# Checks the AGENTS.md hard rules that a script can see. Run from the repository root; exits non-zero on a violation.
set -euo pipefail
status=0

fail() {
    echo "::error::$1"
    status=1
}

# Comments are stripped first: they may discuss what the code must not do.
code_only() { sed -E -e 's://.*$::' -e '/^[[:space:]]*(\*|\/\*)/d' "$1"; }

# Every source file starts with an SPDX line.
missing=$(git ls-files '*.cpp' '*.hpp' '*.h' | xargs -r grep -L '^// SPDX-License-Identifier: Apache-2.0' || true)
[ -z "$missing" ] || fail "missing SPDX header: $(echo $missing)"

# Nothing under include/ names a JSON or MQTT library.
for file in $(git ls-files 'include/*'); do
    if code_only "$file" | grep -qiE 'nlohmann|arduinojson|paho|mosquitto|esp[-_]mqtt|mqtt_client\.h'; then
        fail "$file names a JSON or MQTT library"
    fi
done

# No exceptions or RTTI in the core (everything outside src/port/).
for file in $(git ls-files 'include/*.hpp' 'src/*.cpp' 'src/*.hpp' | grep -v '^src/port/'); do
    if code_only "$file" | grep -qE '\bthrow\b|\bdynamic_cast\b|\btypeid\b'; then
        fail "$file uses throw, dynamic_cast or typeid"
    fi
done

# Only the JSON-RPC codes and MCP's own defines; -32000..-32099 is not ours to allocate.
for file in $(git ls-files 'include/*.hpp' 'src/*.cpp' 'src/*.hpp'); do
    for code in $(code_only "$file" | grep -oE '\-32[0-9]{3}' || true); do
        case "$code" in
            -32700 | -32600 | -32601 | -32602 | -32603 | -32020 | -32021 | -32022) ;;
            *) fail "$file uses error code $code, outside the JSON-RPC and MCP-defined set" ;;
        esac
    done
done

# The version is stated once per packaging format; they must agree.
header_version=$(sed -nE 's/^#define MCP_VERSION_STRING "([0-9.]+)"/\1/p' include/mcp/version.hpp)
parts=$(sed -nE 's/^#define MCP_VERSION_(MAJOR|MINOR|PATCH) ([0-9]+)/\2/p' include/mcp/version.hpp | paste -sd.)
idf_version=$(sed -nE 's/^version: "([0-9.]+)"/\1/p' idf_component.yml)
[ "$header_version" = "$parts" ] || fail "version.hpp says $header_version but its parts say $parts"
[ "$header_version" = "$idf_version" ] || fail "version.hpp says $header_version, idf_component.yml says $idf_version"

exit $status
