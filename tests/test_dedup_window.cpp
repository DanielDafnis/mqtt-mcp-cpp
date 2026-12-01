// SPDX-License-Identifier: Apache-2.0
#include <chrono>
#include <string>

#include "fake/fake_clock.hpp"
#include "mcp/transport/dedup_window.hpp"
#include "test_util.hpp"

using mcp::jsonrpc::Id;
using mcp::test::FakeClock;
using mcp::transport::DedupWindow;
using std::chrono::milliseconds;

namespace {

const Id kNumberOne{std::int64_t{1}};

void test_miss_then_hit() {
    FakeClock clock;
    DedupWindow window(clock);
    MCP_CHECK(!window.find("client", kNumberOne).has_value());
    MCP_CHECK(window.insert("client", kNumberOne, "reply"));
    MCP_CHECK(window.find("client", kNumberOne) == std::string_view("reply"));
    MCP_CHECK(window.size() == 1);
}

void test_key_separates_requesters_and_id_types() {
    FakeClock clock;
    DedupWindow window(clock);
    const Id string_one{mcp::String("1")};
    window.insert("client-a", kNumberOne, "number");
    window.insert("client-a", string_one, "string");
    window.insert("client-b", kNumberOne, "other");
    MCP_CHECK(window.find("client-a", kNumberOne) == std::string_view("number"));
    MCP_CHECK(window.find("client-a", string_one) == std::string_view("string"));
    MCP_CHECK(window.find("client-b", kNumberOne) == std::string_view("other"));
}

void test_requester_cannot_run_into_the_id() {
    FakeClock clock;
    DedupWindow window(clock);
    window.insert("ab", Id{mcp::String("c")}, "first");
    MCP_CHECK(!window.find("a", Id{mcp::String("bc")}).has_value());
}

void test_message_without_an_id_is_not_stored() {
    FakeClock clock;
    DedupWindow window(clock);
    MCP_CHECK(!window.insert("client", Id{}, "reply"));
    MCP_CHECK(!window.find("client", Id{}).has_value());
    MCP_CHECK(window.size() == 0);
}

void test_entries_expire_at_the_ttl() {
    FakeClock clock;
    DedupWindow window(clock, milliseconds(1000));
    window.insert("client", kNumberOne, "reply");
    clock.advance(milliseconds(999));
    MCP_CHECK(window.find("client", kNumberOne).has_value());
    clock.advance(milliseconds(1));
    MCP_CHECK(!window.find("client", kNumberOne).has_value());
    MCP_CHECK(window.size() == 0);
}

void test_a_hit_does_not_extend_the_ttl() {
    FakeClock clock;
    DedupWindow window(clock, milliseconds(1000));
    window.insert("client", kNumberOne, "reply");
    clock.advance(milliseconds(600));
    MCP_CHECK(window.find("client", kNumberOne).has_value());
    clock.advance(milliseconds(600));
    MCP_CHECK(!window.find("client", kNumberOne).has_value());
}

void test_full_window_evicts_the_oldest() {
    FakeClock clock;
    DedupWindow window(clock);
    const std::string reply(200, 'x');
    const std::size_t count = DedupWindow::capacity_bytes() / reply.size() + 10;
    for (std::size_t i = 0; i < count; ++i) {
        MCP_CHECK(window.insert("client", Id{static_cast<std::int64_t>(i)}, reply));
    }
    MCP_CHECK(!window.find("client", kNumberOne).has_value());
    MCP_CHECK(window.find("client", Id{static_cast<std::int64_t>(count - 1)}) == std::string_view(reply));
}

void test_small_replies_share_the_space() {
    FakeClock clock;
    DedupWindow window(clock);
    for (std::int64_t i = 0; i < 40; ++i) {
        window.insert("client", Id{i}, "short reply");
    }
    MCP_CHECK(window.size() == 40);
}

void test_what_cannot_be_stored_returns_false() {
    FakeClock clock;
    DedupWindow window(clock);
    window.insert("client", kNumberOne, "kept");
    const std::string too_large(DedupWindow::capacity_bytes() + 1, 'x');
    MCP_CHECK(!window.insert("client", Id{std::int64_t{2}}, too_large));
    const std::string long_requester(DedupWindow::kMaxKeyBytes, 'r');
    MCP_CHECK(!window.insert(long_requester, kNumberOne, "reply"));
    MCP_CHECK(!window.find(long_requester, kNumberOne).has_value());
    MCP_CHECK(window.find("client", kNumberOne) == std::string_view("kept"));
}

void test_largest_payload_fits() {
    FakeClock clock;
    DedupWindow window(clock);
    const std::string largest(MCP_MAX_PAYLOAD_BYTES, 'x');
    MCP_CHECK(window.insert(std::string(MCP_MAX_TOPIC_LEN, 'r'), kNumberOne, largest));
}

}  // namespace

int main() {
    test_miss_then_hit();
    test_key_separates_requesters_and_id_types();
    test_requester_cannot_run_into_the_id();
    test_message_without_an_id_is_not_stored();
    test_entries_expire_at_the_ttl();
    test_a_hit_does_not_extend_the_ttl();
    test_full_window_evicts_the_oldest();
    test_small_replies_share_the_space();
    test_what_cannot_be_stored_returns_false();
    test_largest_payload_fits();
    return mcp::test::summarize();
}
