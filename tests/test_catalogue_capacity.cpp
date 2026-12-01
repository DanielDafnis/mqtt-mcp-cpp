// SPDX-License-Identifier: Apache-2.0
// A list too large for a reply is refused when its registry is installed and when it is republished: the caller
// is told which list, and the retained document already on the broker is left alone instead of being cleared.
#include <algorithm>
#include <memory>
#include <string>

#include "fake/fake_clock.hpp"
#include "fake/fake_transport.hpp"
#include "fake/requests.hpp"
#include "mcp/mcp.hpp"
#include "test_util.hpp"

using mcp::CatalogueError;
using mcp::test::contains;
using mcp::test::FakeClock;
using mcp::test::FakeTransport;
using mcp::test::message_for;
using mcp::test::request_json;
using mcp::test::SentPublish;

namespace {

constexpr char kToolsTopic[] = "mcp/device-a/tools";
constexpr char kResourcesTopic[] = "mcp/device-a/resources";
constexpr char kPromptsTopic[] = "mcp/device-a/prompts";
// Long enough that a full registry of entries is several times MCP_MAX_PAYLOAD_BYTES.
constexpr std::size_t kLongText = 200;

// Unique text, because ArduinoJson stores identical strings once and that would hide the real cost.
std::string text(std::string_view prefix, int index, std::size_t length) {
    std::string out = std::string(prefix) + std::to_string(index) + "-";
    while (out.size() < length) {
        out.push_back(static_cast<char>('a' + (out.size() * 7 + static_cast<std::size_t>(index)) % 26));
    }
    return out;
}

struct Fixture {
    FakeClock clock;
    FakeTransport transport;
    std::unique_ptr<mcp::McpNode> node;

    Fixture() {
        mcp::Implementation info;
        info.name = "test-node";
        info.version = "1.0";
        node = std::make_unique<mcp::McpNode>(mcp::test::kServerId, mcp::CorrelationMode::Mqtt5Properties, transport,
                                              clock, info);
    }

    std::size_t count_published(std::string_view topic) const {
        return static_cast<std::size_t>(
            std::count_if(transport.published.begin(), transport.published.end(),
                          [topic](const SentPublish& sent) { return sent.topic == topic; }));
    }

    // True if any message on `topic` went out with an empty payload, which would clear the retained document.
    bool cleared(std::string_view topic) const {
        return std::any_of(transport.published.begin(), transport.published.end(),
                           [topic](const SentPublish& sent) { return sent.topic == topic && sent.payload.empty(); });
    }

    std::string ask(std::string_view id, std::string_view method) {
        transport.deliver(message_for(request_json(id, method)));
        return transport.published.empty() ? std::string() : transport.published.back().payload;
    }
};

void add_tool(mcp::protocol::ToolRegistry& registry, int index, std::size_t description_length) {
    mcp::protocol::Tool tool;
    tool.name = mcp::String(text("tool_", index, 12));
    tool.description = mcp::Text(text("tool ", index, description_length));
    tool.input_schema = mcp::schema().required("on", mcp::boolean("flag")).build();
    MCP_CHECK(registry.register_tool(std::move(tool), mcp::protocol::make_tool_handler([] { return "ok"; })));
}

void test_an_oversized_tool_registry_is_not_installed() {
    Fixture fixture;
    auto registry = std::make_unique<mcp::protocol::ToolRegistry>();
    for (int index = 0; index < MCP_MAX_TOOLS; ++index) {
        add_tool(*registry, index, MCP_MAX_DESCRIPTION_LEN);
    }
    const mcp::CatalogueResult installed = fixture.node->server().install_tools(*registry);
    MCP_CHECK(!installed);
    MCP_CHECK(installed.error() == CatalogueError::ToolsListTooLarge);
    MCP_CHECK(fixture.node->server().tools_registry() == nullptr);
    MCP_CHECK(!fixture.node->server().capabilities().tools.has_value());

    MCP_CHECK(fixture.node->start());
    MCP_CHECK(fixture.count_published(kToolsTopic) == 0);
    MCP_CHECK(contains(fixture.ask("1", "tools/list"), "-32601"));
}

void test_a_tool_registry_that_outgrows_a_reply_keeps_its_document() {
    Fixture fixture;
    auto registry = std::make_unique<mcp::protocol::ToolRegistry>();
    add_tool(*registry, 0, 20);
    MCP_CHECK(fixture.node->server().install_tools(*registry));
    MCP_CHECK(fixture.node->start());
    MCP_CHECK(fixture.count_published(kToolsTopic) == 1);

    for (int index = 1; index < MCP_MAX_TOOLS; ++index) {
        add_tool(*registry, index, MCP_MAX_DESCRIPTION_LEN);
    }
    const mcp::CatalogueResult published = fixture.node->publish_capabilities();
    MCP_CHECK(published.error() == CatalogueError::ToolsListTooLarge);
    MCP_CHECK(fixture.count_published(kToolsTopic) == 1);
    MCP_CHECK(!fixture.cleared(kToolsTopic));
    // The live reply is refused whole rather than sent cut short.
    MCP_CHECK(contains(fixture.ask("2", "tools/list"), "-32603"));
}

#ifdef MCP_ENABLE_RESOURCES

void add_resource(mcp::protocol::ResourceRegistry& registry, int index, std::size_t length) {
    mcp::protocol::Resource resource;
    resource.uri = mcp::String(text("sensor://", index, length));
    resource.name = mcp::String(text("name-", index, length));
    resource.title = mcp::String(text("title-", index, length));
    resource.description = mcp::String(text("description-", index, length));
    MCP_CHECK(registry.register_resource(std::move(resource), [](const mcp::RequestContext&, std::string_view uri) {
        return mcp::protocol::ResourceResult::text(uri, "21.5");
    }));
}

void add_template(mcp::protocol::ResourceTemplate tmpl, mcp::protocol::ResourceRegistry& registry) {
    MCP_CHECK(registry.register_template(std::move(tmpl), [](const mcp::RequestContext&, std::string_view uri) {
        return mcp::protocol::ResourceResult::text(uri, "entry");
    }));
}

void test_an_oversized_resource_registry_is_not_installed() {
    Fixture fixture;
    auto registry = std::make_unique<mcp::protocol::ResourceRegistry>();
    for (int index = 0; index < MCP_MAX_RESOURCES; ++index) {
        add_resource(*registry, index, kLongText);
    }
    const mcp::CatalogueResult installed = fixture.node->install_resources(*registry);
    MCP_CHECK(!installed);
    MCP_CHECK(installed.error() == CatalogueError::ResourcesListTooLarge);
    MCP_CHECK(fixture.node->server().resources_registry() == nullptr);
    MCP_CHECK(!fixture.node->server().capabilities().resources.has_value());

    MCP_CHECK(fixture.node->start());
    MCP_CHECK(fixture.count_published(kResourcesTopic) == 0);
    MCP_CHECK(contains(fixture.ask("1", "resources/list"), "-32601"));
}

void test_oversized_templates_are_reported_by_name() {
    // Four full-length fields per template; skipped where a full table of them would still fit one reply.
    constexpr std::size_t kFieldLength = MCP_MAX_TOPIC_LEN - 1;
    if (static_cast<std::size_t>(MCP_MAX_RESOURCE_TEMPLATES) * 4 * kFieldLength <= MCP_MAX_PAYLOAD_BYTES) {
        return;
    }
    Fixture fixture;
    auto registry = std::make_unique<mcp::protocol::ResourceRegistry>();
    add_resource(*registry, 0, 20);
    for (int index = 0; index < MCP_MAX_RESOURCE_TEMPLATES; ++index) {
        mcp::protocol::ResourceTemplate tmpl;
        tmpl.uri_template = mcp::String(text("log-", index, kFieldLength - 7) + "://{id}");
        tmpl.name = mcp::String(text("name-", index, kFieldLength));
        tmpl.title = mcp::String(text("title-", index, kFieldLength));
        tmpl.description = mcp::String(text("description-", index, kFieldLength));
        add_template(std::move(tmpl), *registry);
    }
    MCP_CHECK(fixture.node->install_resources(*registry).error() == CatalogueError::ResourceTemplatesListTooLarge);
    MCP_CHECK(fixture.node->server().resources_registry() == nullptr);
}

void test_a_resource_registry_that_outgrows_a_reply_keeps_its_document() {
    Fixture fixture;
    auto registry = std::make_unique<mcp::protocol::ResourceRegistry>();
    add_resource(*registry, 0, 20);
    MCP_CHECK(fixture.node->install_resources(*registry));
    MCP_CHECK(fixture.node->start());
    MCP_CHECK(fixture.count_published(kResourcesTopic) == 1);
    const std::string first_document = fixture.transport.published.back().payload;

    for (int index = 1; index < MCP_MAX_RESOURCES; ++index) {
        add_resource(*registry, index, kLongText);
    }
    const mcp::CatalogueResult published = fixture.node->publish_capabilities();
    MCP_CHECK(published.error() == CatalogueError::ResourcesListTooLarge);
    MCP_CHECK(fixture.count_published(kResourcesTopic) == 1);
    MCP_CHECK(!fixture.cleared(kResourcesTopic));
    MCP_CHECK(contains(first_document, "sensor://0-"));
    MCP_CHECK(contains(fixture.ask("2", "resources/list"), "-32603"));
}

#endif  // MCP_ENABLE_RESOURCES

#ifdef MCP_ENABLE_PROMPTS

void add_prompt(mcp::protocol::PromptRegistry& registry, int index, std::size_t length) {
    mcp::protocol::Prompt prompt;
    prompt.name = mcp::String(text("prompt-", index, length));
    prompt.title = mcp::String(text("title-", index, length));
    prompt.description = mcp::String(text("description-", index, length));
    MCP_CHECK(registry.register_prompt(std::move(prompt), [](const mcp::RequestContext&, const mcp::json::Value&) {
        return mcp::protocol::PromptResult::single(mcp::protocol::Role::User, "Report the temperature.");
    }));
}

void test_an_oversized_prompt_registry_is_not_installed() {
    Fixture fixture;
    auto registry = std::make_unique<mcp::protocol::PromptRegistry>();
    for (int index = 0; index < MCP_MAX_PROMPTS; ++index) {
        add_prompt(*registry, index, kLongText);
    }
    const mcp::CatalogueResult installed = fixture.node->install_prompts(*registry);
    MCP_CHECK(installed.error() == CatalogueError::PromptsListTooLarge);
    MCP_CHECK(fixture.node->server().prompts_registry() == nullptr);
    MCP_CHECK(!fixture.node->server().capabilities().prompts.has_value());

    MCP_CHECK(fixture.node->start());
    MCP_CHECK(fixture.count_published(kPromptsTopic) == 0);
    MCP_CHECK(contains(fixture.ask("1", "prompts/list"), "-32601"));
}

void test_a_prompt_registry_that_outgrows_a_reply_keeps_its_document() {
    Fixture fixture;
    auto registry = std::make_unique<mcp::protocol::PromptRegistry>();
    add_prompt(*registry, 0, 20);
    MCP_CHECK(fixture.node->install_prompts(*registry));
    MCP_CHECK(fixture.node->start());
    MCP_CHECK(fixture.count_published(kPromptsTopic) == 1);

    for (int index = 1; index < MCP_MAX_PROMPTS; ++index) {
        add_prompt(*registry, index, kLongText);
    }
    MCP_CHECK(fixture.node->publish_capabilities().error() == CatalogueError::PromptsListTooLarge);
    MCP_CHECK(fixture.count_published(kPromptsTopic) == 1);
    MCP_CHECK(!fixture.cleared(kPromptsTopic));
    MCP_CHECK(contains(fixture.ask("2", "prompts/list"), "-32603"));
}

#endif  // MCP_ENABLE_PROMPTS

#if defined(MCP_ENABLE_RESOURCES) && defined(MCP_ENABLE_PROMPTS)

// One list that no longer fits must not stop the others from being republished.
void test_lists_that_fit_are_still_published_and_the_first_failure_is_named() {
    Fixture fixture;
    auto resources = std::make_unique<mcp::protocol::ResourceRegistry>();
    auto prompts = std::make_unique<mcp::protocol::PromptRegistry>();
    add_resource(*resources, 0, 20);
    add_prompt(*prompts, 0, 20);
    MCP_CHECK(fixture.node->install_resources(*resources));
    MCP_CHECK(fixture.node->install_prompts(*prompts));
    MCP_CHECK(fixture.node->start());

    for (int index = 1; index < MCP_MAX_RESOURCES; ++index) {
        add_resource(*resources, index, kLongText);
    }
    add_prompt(*prompts, 1, 20);
    MCP_CHECK(fixture.node->publish_capabilities().error() == CatalogueError::ResourcesListTooLarge);
    MCP_CHECK(fixture.count_published(kResourcesTopic) == 1);
    MCP_CHECK(fixture.count_published(kPromptsTopic) == 2);
    MCP_CHECK(contains(fixture.transport.published.back().payload, "prompt-1-"));

    // Adding a tool republishes too; the tool was added, so its own result is success.
    MCP_CHECK(fixture.node->add_tool("toggle", "Toggles.", [] { return "ok"; }));
    MCP_CHECK(fixture.count_published(kToolsTopic) == 1);
    MCP_CHECK(fixture.count_published(kResourcesTopic) == 1);
}

#endif

void test_error_names() {
    MCP_CHECK(std::string(mcp::node::to_string(CatalogueError::None)) == "None");
    MCP_CHECK(std::string(mcp::node::to_string(CatalogueError::ToolsListTooLarge)) == "ToolsListTooLarge");
    MCP_CHECK(std::string(mcp::node::to_string(CatalogueError::ResourcesListTooLarge)) == "ResourcesListTooLarge");
    MCP_CHECK(std::string(mcp::node::to_string(CatalogueError::ResourceTemplatesListTooLarge)) ==
              "ResourceTemplatesListTooLarge");
    MCP_CHECK(std::string(mcp::node::to_string(CatalogueError::PromptsListTooLarge)) == "PromptsListTooLarge");
    MCP_CHECK(sizeof(mcp::CatalogueResult) == 1);
}

}  // namespace

int main() {
    test_an_oversized_tool_registry_is_not_installed();
    test_a_tool_registry_that_outgrows_a_reply_keeps_its_document();
#ifdef MCP_ENABLE_RESOURCES
    test_an_oversized_resource_registry_is_not_installed();
    test_oversized_templates_are_reported_by_name();
    test_a_resource_registry_that_outgrows_a_reply_keeps_its_document();
#endif
#ifdef MCP_ENABLE_PROMPTS
    test_an_oversized_prompt_registry_is_not_installed();
    test_a_prompt_registry_that_outgrows_a_reply_keeps_its_document();
#endif
#if defined(MCP_ENABLE_RESOURCES) && defined(MCP_ENABLE_PROMPTS)
    test_lists_that_fit_are_still_published_and_the_first_failure_is_named();
#endif
    test_error_names();
    return mcp::test::summarize();
}
