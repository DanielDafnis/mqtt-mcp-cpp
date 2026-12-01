// SPDX-License-Identifier: Apache-2.0
#include <string>

#include "mcp/transport/device_id.hpp"
#include "test_util.hpp"

using mcp::transport::DeviceId;
using mcp::transport::is_valid_device_id;

namespace {

void test_grammar() {
    for (const char* id : {"a", "A9", "device-1", "under_score", "esp32-tool-server"}) {
        MCP_CHECK(is_valid_device_id(id));
    }
    for (const char* id : {"", "a/b", "a+b", "a#b", "$sys", "a b", "a.b", "a\tb", "caf\xc3\xa9"}) {
        MCP_CHECK(!is_valid_device_id(id));
    }
}

void test_length_limit() {
    MCP_CHECK(is_valid_device_id(std::string(64, 'a')));
    MCP_CHECK(!is_valid_device_id(std::string(65, 'a')));
}

void test_embedded_nul_is_refused() { MCP_CHECK(!is_valid_device_id(std::string_view("a\0b", 3))); }

void test_device_id_class() {
    const DeviceId good("device-1");
    MCP_CHECK(good.valid());
    MCP_CHECK(good.view() == "device-1");

    const DeviceId bad("bad/id");
    MCP_CHECK(!bad.valid());
    MCP_CHECK(bad.view().empty());
    MCP_CHECK(!DeviceId().valid());

    MCP_CHECK(DeviceId::make("device-1").has_value());
    MCP_CHECK(!DeviceId::make("bad/id").has_value());
    MCP_CHECK(good == DeviceId("device-1"));
    MCP_CHECK(good != DeviceId("device-2"));
}

}  // namespace

int main() {
    test_grammar();
    test_length_limit();
    test_embedded_nul_is_refused();
    test_device_id_class();
    return mcp::test::summarize();
}
