// SPDX-License-Identifier: Apache-2.0
// A request that can't be sent whole is not sent at all, and the caller is told at once.
#include <chrono>
#include <memory>
#include <optional>
#include <string>

#include "fake/fake_clock.hpp"
#include "fake/fake_transport.hpp"
#include "fake/requests.hpp"
#include "mcp/mcp.hpp"
#include "test_util.hpp"

using mcp::test::contains;
using mcp::test::FakeClock;
using mcp::test::FakeTransport;
using std::chrono::seconds;

namespace {

struct Fixture {
    FakeClock clock;
    FakeTransport transport;
    std::unique_ptr<mcp::McpNode> node;
    int callbacks = 0;
    std::optional<mcp::LocalFailure> failure;

    Fixture() {
        mcp::Implementation info;
        info.name = "client";
        info.version = "1.0";
        node =
            std::make_unique<mcp::McpNode>("client-1", mcp::CorrelationMode::Mqtt5Properties, transport, clock, info);
    }

    bool call(std::size_t bytes, char fill) {
        mcp::json::Value arguments = mcp::args();
        arguments.set("s", std::string(bytes, fill));
        return node->call_tool("peer", "tool", arguments, seconds(5), [this](const mcp::ToolCallResult& result) {
            ++callbacks;
            failure = result.failure();
        });
    }
};

void check_refused(Fixture& fixture, bool returned) {
    MCP_CHECK(!returned);
    MCP_CHECK(fixture.transport.published.empty());
    MCP_CHECK(fixture.callbacks == 1);
    MCP_CHECK(fixture.failure == mcp::LocalFailure::CapacityExceeded);
}

void test_a_small_request_is_sent_whole() {
    Fixture fixture;
    MCP_CHECK(fixture.call(100, 'x'));
    MCP_CHECK(fixture.transport.published.size() == 1);
    MCP_CHECK(contains(fixture.transport.published[0].payload, std::string(100, 'x')));
    MCP_CHECK(fixture.callbacks == 0);
}

void test_a_request_past_the_limit_is_not_sent() {
    Fixture fixture;
    check_refused(fixture, fixture.call(MCP_MAX_PAYLOAD_BYTES + 100, 'x'));
}

// Quotes double when escaped, so this fits in memory but not in the payload buffer.
void test_a_request_that_only_grows_when_escaped_is_not_sent() {
    Fixture fixture;
    check_refused(fixture, fixture.call(MCP_MAX_PAYLOAD_BYTES * 3 / 4, '"'));
}

// Scans every size: a published request must always carry its full argument.
void test_nothing_is_sent_incomplete_at_any_size() {
    for (std::size_t bytes = 100; bytes <= MCP_MAX_PAYLOAD_BYTES + 200; bytes += 100) {
        Fixture fixture;
        if (fixture.call(bytes, 'x')) {
            MCP_CHECK(fixture.transport.published.size() == 1);
            MCP_CHECK(contains(fixture.transport.published[0].payload, std::string(bytes, 'x')));
        } else {
            MCP_CHECK(fixture.transport.published.empty());
            MCP_CHECK(fixture.callbacks == 1);
        }
    }
}

void test_a_refused_request_does_not_stay_pending() {
    Fixture fixture;
    for (int i = 0; i < MCP_MAX_PENDING_REQUESTS + 5; ++i) {
        MCP_CHECK(!fixture.call(MCP_MAX_PAYLOAD_BYTES + 100, 'x'));
    }
    MCP_CHECK(fixture.callbacks == MCP_MAX_PENDING_REQUESTS + 5);
    MCP_CHECK(fixture.failure == mcp::LocalFailure::CapacityExceeded);
    MCP_CHECK(fixture.call(100, 'x'));
    MCP_CHECK(fixture.transport.published.size() == 1);
}

}  // namespace

int main() {
    test_a_small_request_is_sent_whole();
    test_a_request_past_the_limit_is_not_sent();
    test_a_request_that_only_grows_when_escaped_is_not_sent();
    test_nothing_is_sent_incomplete_at_any_size();
    test_a_refused_request_does_not_stay_pending();
    return mcp::test::summarize();
}
