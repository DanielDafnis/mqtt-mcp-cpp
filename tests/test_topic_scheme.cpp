// SPDX-License-Identifier: Apache-2.0
#include <string>
#include <string_view>

#include "mcp/transport/topic_scheme.hpp"
#include "test_util.hpp"

using namespace mcp::transport::topic;
using mcp::transport::CorrelationMode;

namespace {

constexpr auto kProps = CorrelationMode::Mqtt5Properties;
constexpr auto kPair = CorrelationMode::TopicPair;

void test_exact_topics_mqtt5_mode() {
    MCP_CHECK(std::string_view(request("b", "a", kProps)) == "mcp/b/rpc/request");
    MCP_CHECK(std::string_view(request_filter("b", kProps)) == "mcp/b/rpc/request");
    MCP_CHECK(std::string_view(response("a", "b", kProps)) == "mcp/a/rpc/response");
    MCP_CHECK(std::string_view(response_filter("a", kProps)) == "mcp/a/rpc/response");
}

void test_exact_topics_topic_pair_mode() {
    MCP_CHECK(std::string_view(request("b", "a", kPair)) == "mcp/b/rpc/request/a");
    MCP_CHECK(std::string_view(request_filter("b", kPair)) == "mcp/b/rpc/request/+");
    MCP_CHECK(std::string_view(response("a", "b", kPair)) == "mcp/a/rpc/response/b");
    MCP_CHECK(std::string_view(response_filter("a", kPair)) == "mcp/a/rpc/response/+");
}

void test_document_topics_round_trip() {
    MCP_CHECK(device_from_presence(presence("d1")) == mcp::String("d1"));
    MCP_CHECK(device_from_capability(capability("d1")) == mcp::String("d1"));
    MCP_CHECK(device_from_tools(tools("d1")) == mcp::String("d1"));
    MCP_CHECK(device_from_resources(resources("d1")) == mcp::String("d1"));
    MCP_CHECK(device_from_prompts(prompts("d1")) == mcp::String("d1"));
    MCP_CHECK(std::string_view(resources("d1")) == "mcp/d1/resources");
    MCP_CHECK(std::string_view(prompts("d1")) == "mcp/d1/prompts");
    MCP_CHECK(device_from_response(response("d1", "x", kProps)) == mcp::String("d1"));
}

void test_document_filters_use_a_single_level_wildcard() {
    for (const mcp::String& filter :
         {presence_filter(), capability_filter(), tools_filter(), resources_filter(), prompts_filter()}) {
        MCP_CHECK(mcp::test::contains(filter, "mcp/+/"));
        MCP_CHECK(!mcp::test::contains(filter, "#"));
    }
}

void test_catalogue_topics_do_not_cross_match() {
    MCP_CHECK(!device_from_resources(tools("d1")));
    MCP_CHECK(!device_from_prompts(resources("d1")));
    MCP_CHECK(!device_from_tools(prompts("d1")));
    MCP_CHECK(!device_from_resources("mcp/d1/res/resources"));
    MCP_CHECK(!device_from_resources("mcp/+/resources"));
    MCP_CHECK(!device_from_prompts("mcp/a/b/prompts"));
    MCP_CHECK(!device_from_prompts("mcp//prompts"));
}

void test_is_request() {
    MCP_CHECK(is_request("b", kProps, "mcp/b/rpc/request"));
    MCP_CHECK(!is_request("b", kProps, "mcp/c/rpc/request"));
    MCP_CHECK(!is_request("b", kProps, "mcp/b/rpc/request/a"));
    MCP_CHECK(is_request("b", kPair, "mcp/b/rpc/request/a"));
    MCP_CHECK(!is_request("b", kPair, "mcp/b/rpc/request"));
    MCP_CHECK(!is_request("b", kPair, "mcp/b/rpc/request/a/extra"));
    MCP_CHECK(!is_request("b", kPair, "mcp/b/rpc/request/+"));
    MCP_CHECK(!is_request("b", kPair, "mcp/b/rpc/request/"));
}

void test_is_response() {
    MCP_CHECK(is_response("a", kProps, "mcp/a/rpc/response"));
    MCP_CHECK(!is_response("a", kProps, "mcp/z/rpc/response"));
    MCP_CHECK(is_response("a", kPair, "mcp/a/rpc/response/b"));
    MCP_CHECK(!is_response("a", kPair, "mcp/a/rpc/response/#"));
}

void test_requester_from_request() {
    MCP_CHECK(requester_from_request("mcp/b/rpc/request/a", kPair) == mcp::String("a"));
    MCP_CHECK(!requester_from_request("mcp/b/rpc/request/a", kProps).has_value());
    MCP_CHECK(!requester_from_request("mcp/b/rpc/request/bad/id", kPair).has_value());
    MCP_CHECK(!requester_from_request("mcp/b/rpc/request/+", kPair).has_value());
    MCP_CHECK(!requester_from_request("nonsense", kPair).has_value());
}

void test_parsers_reject_bad_devices() {
    MCP_CHECK(!device_from_response("mcp/bad+id/rpc/response").has_value());
    MCP_CHECK(!device_from_response("mcp//rpc/response").has_value());
    MCP_CHECK(!device_from_response("other/a/rpc/response").has_value());
    MCP_CHECK(!device_from_presence("mcp/a/b/presence").has_value());
    MCP_CHECK(!device_from_presence("").has_value());
}

void test_resource_topic_length_limit() {
    MCP_CHECK(resource("d", "r").has_value());
    MCP_CHECK(!resource("d", std::string(MCP_MAX_TOPIC_LEN, 'r')).has_value());
}

}  // namespace

int main() {
    test_exact_topics_mqtt5_mode();
    test_exact_topics_topic_pair_mode();
    test_document_topics_round_trip();
    test_document_filters_use_a_single_level_wildcard();
    test_catalogue_topics_do_not_cross_match();
    test_is_request();
    test_is_response();
    test_requester_from_request();
    test_parsers_reject_bad_devices();
    test_resource_topic_length_limit();
    return mcp::test::summarize();
}
