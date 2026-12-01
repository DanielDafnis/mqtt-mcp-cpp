# Resources and prompts

Besides tools, MCP defines **resources** (data a device lets others read, each
with a URI) and **prompts** (named message templates). Both are optional
here: they are compiled in by default on a host and can be switched off with
`MCP_ENABLE_RESOURCES=OFF` and `MCP_ENABLE_PROMPTS=OFF` for a tools-only
device.

Each uses a registry the application owns and then installs on the node.

## Resources

```cpp
mcp::protocol::ResourceRegistry resources;

mcp::protocol::Resource temperature;
temperature.uri = "sensor://temperature";
temperature.name = "temperature";
temperature.mime_type = "text/plain";

const bool registered = resources.register_resource(
    std::move(temperature), [](const mcp::RequestContext&, std::string_view uri) {
        return mcp::protocol::ResourceResult::text(uri, read_temperature_text());
    });

if (const mcp::CatalogueResult installed = node.install_resources(resources); !installed) {
    log("resources not served: %s", to_string(installed.error()));
}
```

- `register_resource()` adds one fixed URI. `register_template()` adds a URI
  template, for a family of resources; exact URIs match before templates.
- The handler runs for `resources/read` and returns text or a base64 blob.
- `install_resources()` takes two cache times: how long callers may cache the
  list (60 s by default) and a read (5 s by default). A handler can override
  the read time per response.
- The registry must outlive the node.

## Prompts

```cpp
mcp::protocol::PromptRegistry prompts;

mcp::protocol::Prompt report;
report.name = "status_report";

const bool registered = prompts.register_prompt(
    std::move(report), [](const mcp::RequestContext&, const mcp::json::Value&) {
        return mcp::protocol::PromptResult::single(mcp::protocol::Role::User, "Report the temperature.");
    });

if (const mcp::CatalogueResult installed = node.install_prompts(prompts); !installed) {
    log("prompts not served: %s", to_string(installed.error()));
}
```

The handler runs for `prompts/get` and receives the caller's arguments.

## What gets published

Installing a registry adds `resources/list`, `resources/templates/list`,
`resources/read`, `prompts/list` and `prompts/get` to the device, and
publishes the lists as retained documents on `mcp/<device>/resources` and
`mcp/<device>/prompts`, next to the tools document.

A caller that wants to follow changes sends `subscriptions/listen`. The reply
names the retained topics to subscribe to, and the broker delivers each new
version of a list.

## When a list is too large

Every list has to fit in one message of `MCP_MAX_PAYLOAD_BYTES`. If one does
not, `install_resources()` or `install_prompts()` returns a `CatalogueResult`
naming it (`ResourcesListTooLarge`, `ResourceTemplatesListTooLarge`,
`PromptsListTooLarge`). That list is then not published, the previous
retained document stays on the broker, and the live `*/list` request answers
with an error until the registry is made smaller.
