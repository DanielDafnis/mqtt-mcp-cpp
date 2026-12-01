// SPDX-License-Identifier: Apache-2.0
#include <string>
#include <string_view>

#include "mcp/detail/record_ring.hpp"
#include "test_util.hpp"

using mcp::detail::record_ring;

namespace {

using Ring = record_ring<256>;

bool put(Ring& ring, std::string_view key, std::string_view value, std::int64_t time = 0) {
    auto reservation = ring.reserve(key, value.size());
    if (!reservation) {
        return false;
    }
    if (!value.empty()) {
        std::memcpy(reservation.data, value.data(), value.size());
    }
    return ring.commit(value.size(), time);
}

void test_stores_and_finds() {
    Ring ring;
    MCP_CHECK(ring.empty());
    MCP_CHECK(!ring.find("a").has_value());
    MCP_CHECK(put(ring, "a", "one"));
    MCP_CHECK(put(ring, "b", "two"));
    MCP_CHECK(ring.size() == 2);
    MCP_CHECK(ring.find("a") == std::string_view("one"));
    MCP_CHECK(ring.find("b") == std::string_view("two"));
    MCP_CHECK(ring.check_invariants());
}

void test_same_key_replaces() {
    Ring ring;
    put(ring, "a", "old");
    put(ring, "a", "new");
    MCP_CHECK(ring.size() == 1);
    MCP_CHECK(ring.find("a") == std::string_view("new"));
    MCP_CHECK(ring.check_invariants());
}

void test_empty_value_is_found() {
    Ring ring;
    MCP_CHECK(put(ring, "a", ""));
    MCP_CHECK(ring.find("a") == std::string_view(""));
}

void test_oldest_is_dropped_when_full() {
    Ring ring;
    const std::string value(60, 'x');
    for (int i = 0; i < 10; ++i) {
        MCP_CHECK(put(ring, std::to_string(i), value));
        MCP_CHECK(ring.check_invariants());
        MCP_CHECK(ring.used_bytes() <= Ring::capacity_bytes());
    }
    MCP_CHECK(!ring.find("0").has_value());
    MCP_CHECK(ring.find("9") == std::string_view(value));
}

void test_variable_sizes_survive_many_wraps() {
    Ring ring;
    for (int i = 0; i < 5000; ++i) {
        const std::string key = std::to_string(i);
        const std::string value(static_cast<std::size_t>(i % 90), static_cast<char>('a' + i % 26));
        MCP_CHECK(put(ring, key, value));
        MCP_CHECK(ring.find(key) == std::string_view(value));
        MCP_CHECK(ring.check_invariants());
    }
}

void test_too_large_is_refused_and_keeps_contents() {
    Ring ring;
    put(ring, "a", "one");
    MCP_CHECK(!ring.reserve("key", Ring::capacity_bytes()));
    MCP_CHECK(ring.find("a") == std::string_view("one"));
    MCP_CHECK(Ring::max_value_size(std::string(300, 'k').size()) == 0);
}

void test_largest_value_fits_an_empty_ring() {
    Ring ring;
    const std::size_t largest = Ring::max_value_size(1);
    MCP_CHECK(put(ring, "a", std::string(largest, 'x')));
    MCP_CHECK(!ring.reserve("a", largest + 1));
    MCP_CHECK(ring.check_invariants());
}

void test_expire_uses_the_age_boundary() {
    Ring ring;
    put(ring, "old", "1", 100);
    put(ring, "new", "2", 200);
    MCP_CHECK(ring.expire(199, 100) == 0);
    MCP_CHECK(ring.expire(200, 100) == 1);
    MCP_CHECK(!ring.find("old").has_value());
    MCP_CHECK(ring.find("new").has_value());
    MCP_CHECK(ring.size() == 1);
    MCP_CHECK(ring.check_invariants());
}

void test_remove_and_clear() {
    Ring ring;
    put(ring, "a", "1");
    put(ring, "b", "2");
    MCP_CHECK(ring.remove("a"));
    MCP_CHECK(!ring.remove("a"));
    MCP_CHECK(!ring.find("a").has_value());
    MCP_CHECK(ring.find("b").has_value());
    ring.clear();
    MCP_CHECK(ring.empty());
    MCP_CHECK(ring.used_bytes() == 0);
    MCP_CHECK(ring.check_invariants());
}

void test_reservation_rules() {
    Ring ring;
    auto reservation = ring.reserve("a", 4);
    MCP_CHECK(static_cast<bool>(reservation));
    MCP_CHECK(reservation.capacity >= 4);
    MCP_CHECK(!ring.reserve("b", 1));
    ring.cancel();
    MCP_CHECK(ring.empty());
    MCP_CHECK(!ring.commit(0, 0));

    auto second = ring.reserve("a", 4);
    MCP_CHECK(!ring.commit(second.capacity + 1, 0));
    MCP_CHECK(ring.empty());
    MCP_CHECK(ring.check_invariants());
}

}  // namespace

int main() {
    test_stores_and_finds();
    test_same_key_replaces();
    test_empty_value_is_found();
    test_oldest_is_dropped_when_full();
    test_variable_sizes_survive_many_wraps();
    test_too_large_is_refused_and_keeps_contents();
    test_largest_value_fits_an_empty_ring();
    test_expire_uses_the_age_boundary();
    test_remove_and_clear();
    test_reservation_rules();
    return mcp::test::summarize();
}
