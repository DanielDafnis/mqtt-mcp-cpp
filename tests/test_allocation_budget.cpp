// SPDX-License-Identifier: Apache-2.0
// Holds the embedded profile with the ArduinoJson backend to what the ESP32-S2 measured: no C++ allocation per
// request after startup. Other builds skip the checks: the promise rests on that backend's fixed pools.
// This file replaces global operator new, which is safe here because each test is its own program.
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <new>
#include <string>

#include "fake/fake_clock.hpp"
#include "fake/fake_transport.hpp"
#include "fake/requests.hpp"
#include "mcp/mcp.hpp"
#include "test_util.hpp"

namespace {
std::atomic<long> g_allocations{0};
}

void* operator new(std::size_t size) {
    ++g_allocations;
    void* memory = std::malloc(size == 0 ? 1 : size);
    if (memory == nullptr) {
        std::abort();
    }
    return memory;
}
void operator delete(void* memory) noexcept { std::free(memory); }
void operator delete(void* memory, std::size_t) noexcept { std::free(memory); }

namespace {

using mcp::test::message_for;
using mcp::test::request_json;

struct Fixture {
    mcp::test::FakeClock clock;
    mcp::test::FakeTransport transport;
    std::unique_ptr<mcp::ConnectionManager> manager;
    std::unique_ptr<mcp::McpNode> node;

    Fixture() {
        manager = std::make_unique<mcp::ConnectionManager>(transport);
        mcp::Implementation info;
        info.name = "a-server-name-past-small-string-storage";
        info.version = "1.0.0-a-long-version-string";
        info.description = mcp::String("A description long enough to need the heap as a temporary string.");
        node = std::make_unique<mcp::McpNode>(mcp::test::kServerId, mcp::CorrelationMode::Mqtt5Properties, *manager,
                                              clock, info);
        MCP_CHECK(node->add_tool("set_a_value_with_a_long_tool_name",
                                 "A description long enough to need a temporary string.",
                                 mcp::schema().required("on", mcp::boolean("true = on, false = off")),
                                 [](const mcp::ToolArgs& args) { return args.get_bool("on") ? "on" : "off"; }));
        MCP_CHECK(node->start());
    }
};

// The allocations made inside the node for `repeats` requests; the requests are prepared beforehand.
long allocations_for(mcp::McpServer& server, std::string_view method, std::string_view params, int repeats) {
    std::unique_ptr<mcp::transport::MqttMessage> messages[8];
    long total = 0;
    for (int i = 0; i < repeats; ++i) {
        const std::string payload = request_json(std::to_string(i + 1000), method, params);
        auto message = std::make_unique<mcp::transport::MqttMessage>(message_for(payload));
        const long before = g_allocations;
        server.handle_message(*message);
        total += g_allocations - before;
    }
    return total;
}

void test_embedded_budget() {
#if defined(MCP_PROFILE_EMBEDDED) && defined(MCP_JSON_BACKEND_ARDUINOJSON)
    Fixture fixture;
    mcp::McpServer& server = fixture.node->server();
    constexpr int kRepeats = 50;
    const char* const set_call = R"("name":"set_a_value_with_a_long_tool_name","arguments":{"on":true},)";
    allocations_for(server, "tools/call", set_call, 1);

    MCP_CHECK(allocations_for(server, "tools/call", set_call, kRepeats) == 0);
    MCP_CHECK(allocations_for(server, "tools/list", "", kRepeats) == 0);
    MCP_CHECK(allocations_for(server, "server/discover", "", kRepeats) == 0);
    MCP_CHECK(mcp::json::pool_stats().heap_fallbacks == 0);
#else
    std::puts("SKIPPED: the zero-allocation budget covers the embedded profile with the ArduinoJson backend");
#endif
}

}  // namespace

int main() {
    test_embedded_budget();
    return mcp::test::summarize();
}
