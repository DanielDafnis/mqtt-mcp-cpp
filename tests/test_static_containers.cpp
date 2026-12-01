// SPDX-License-Identifier: Apache-2.0
// The fixed-capacity types behind the embedded profile, checked directly under every build profile.
#include <memory>
#include <string>
#include <string_view>

#include "mcp/detail/inplace_function.hpp"
#include "mcp/detail/static_map.hpp"
#include "mcp/detail/static_string.hpp"
#include "mcp/detail/static_vector.hpp"
#include "mcp/transport/transport.hpp"
#include "test_util.hpp"

using mcp::detail::inplace_function;
using mcp::detail::static_map;
using mcp::detail::static_string;
using mcp::detail::static_vector;

namespace {

void test_string_holds_and_truncates() {
    static_string<4> text;
    MCP_CHECK(text.empty());
    MCP_CHECK(text.assign(std::string_view("abcd")));
    MCP_CHECK(std::string_view(text) == "abcd");
    MCP_CHECK(!text.overflowed());
    MCP_CHECK(!text.assign(std::string_view("abcde")));
    MCP_CHECK(text.overflowed());
    MCP_CHECK(std::string_view(text) == "abcd");
    MCP_CHECK(text.size() == 4);
    MCP_CHECK(text.c_str()[4] == '\0');
}

void test_string_append_overflow_sticks_until_assign() {
    static_string<4> text;
    MCP_CHECK(text.append("ab"));
    MCP_CHECK(!text.append("cde"));
    MCP_CHECK(std::string_view(text) == "abcd");
    MCP_CHECK(text.overflowed());
    MCP_CHECK(text.assign(std::string_view("x")));
    MCP_CHECK(!text.overflowed());
}

void test_vector_stops_at_capacity() {
    static_vector<int, 2> values;
    MCP_CHECK(values.push_back(1));
    MCP_CHECK(values.push_back(2));
    MCP_CHECK(values.full());
    MCP_CHECK(!values.push_back(3));
    MCP_CHECK(values.size() == 2);
    MCP_CHECK(values[1] == 2);
}

void test_vector_erase_and_lifetimes() {
    auto counter = std::make_shared<int>(0);
    {
        static_vector<std::shared_ptr<int>, 3> values;
        values.push_back(counter);
        values.push_back(counter);
        values.push_back(counter);
        MCP_CHECK(counter.use_count() == 4);
        values.erase(values.begin());
        MCP_CHECK(values.size() == 2);
        MCP_CHECK(counter.use_count() == 3);

        static_vector<std::shared_ptr<int>, 3> copy = values;
        MCP_CHECK(counter.use_count() == 5);
    }
    MCP_CHECK(counter.use_count() == 1);
}

void test_map() {
    static_map<int, int, 2> map;
    MCP_CHECK(map.insert_or_assign(1, 10));
    MCP_CHECK(map.insert_or_assign(1, 11));
    MCP_CHECK(map.size() == 1);
    MCP_CHECK(map.find(1)->second == 11);
    MCP_CHECK(map.insert_or_assign(2, 20));
    MCP_CHECK(!map.insert_or_assign(3, 30));
    MCP_CHECK(!map.contains(3));
    MCP_CHECK(map.erase(1));
    MCP_CHECK(!map.erase(1));
    MCP_CHECK(map.size() == 1);
}

void test_function() {
    int total = 0;
    inplace_function<void(int), 32> add = [&total](int value) { total += value; };
    MCP_CHECK(static_cast<bool>(add));
    add(2);
    inplace_function<void(int), 32> moved = std::move(add);
    moved(3);
    MCP_CHECK(total == 5);

    inplace_function<void(int), 32> empty;
    MCP_CHECK(!static_cast<bool>(empty));
}

void test_function_destroys_its_capture() {
    auto counter = std::make_shared<int>(0);
    {
        inplace_function<void(), 32> keep = [counter] {};
        MCP_CHECK(counter.use_count() == 2);
    }
    MCP_CHECK(counter.use_count() == 1);
}

void test_user_properties() {
    mcp::transport::UserProperties properties;
    MCP_CHECK(properties.empty());
    MCP_CHECK(properties.add("a", "1"));
    MCP_CHECK(properties.add("b", "2"));
    MCP_CHECK(properties.size() == 2);
    MCP_CHECK(properties[1].key == "b");
    MCP_CHECK(properties[1].value == "2");
    MCP_CHECK(properties[5].key.empty());
    int visited = 0;
    for (const auto& property : properties) {
        MCP_CHECK(!property.key.empty());
        ++visited;
    }
    MCP_CHECK(visited == 2);
    MCP_CHECK(properties.bytes_used() == properties.packed().size());
}

void test_user_properties_limits() {
#ifdef MCP_PROFILE_EMBEDDED
    mcp::transport::UserProperties properties;
    for (int i = 0; i < MCP_MAX_USER_PROPERTIES; ++i) {
        MCP_CHECK(properties.add("k", "v"));
    }
    MCP_CHECK(!properties.add("k", "v"));
    MCP_CHECK(properties.size() == MCP_MAX_USER_PROPERTIES);

    mcp::transport::UserProperties large;
    MCP_CHECK(!large.add(std::string(MCP_MAX_USER_PROPERTY_BYTES, 'k'), "v"));
    MCP_CHECK(large.empty());
#endif
}

}  // namespace

int main() {
    test_string_holds_and_truncates();
    test_string_append_overflow_sticks_until_assign();
    test_vector_stops_at_capacity();
    test_vector_erase_and_lifetimes();
    test_map();
    test_function();
    test_function_destroys_its_capture();
    test_user_properties();
    test_user_properties_limits();
    return mcp::test::summarize();
}
