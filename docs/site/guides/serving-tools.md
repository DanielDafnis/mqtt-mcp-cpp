# Serving tools

A tool is a name, a description, a schema for its arguments and a handler.
`add_tool()` takes all four.

```cpp
const mcp::AddToolResult added =
    node.add_tool("set_brightness", "Sets the lamp's brightness.",
                  mcp::schema()
                      .required("percent", mcp::integer("0 to 100"))
                      .optional("fade", mcp::boolean("fade instead of jumping")),
                  [](const mcp::ToolArgs& args) {
                      const auto percent = args.get_int("percent");
                      if (percent < 0 || percent > 100) {
                          return mcp::ToolResult::error("percent must be between 0 and 100");
                      }
                      set_brightness(static_cast<int>(percent), args.get_bool("fade"));
                      return mcp::ToolResult::text("ok");
                  });
if (!added) {
    log("set_brightness was refused: %s", to_string(added.error()));
}
```

## Names

A tool name is 1 to 128 characters from letters, digits, `_`, `.` and `-`.
Adding a tool with a name that already exists replaces it.

## Schemas

`mcp::schema()` starts a schema; `.required(name, type)` and
`.optional(name, type)` add arguments. The types:

| Helper | Accepts |
| --- | --- |
| `mcp::boolean(description)` | `true` or `false` |
| `mcp::integer(description)` | a whole number |
| `mcp::number(description)` | any number |
| `mcp::text(description)` | a string |
| `mcp::array_of(items, description)` | an array whose elements match `items` |

The library checks every call against the schema **before** the handler runs.
A call with a missing or mistyped argument gets a tool-error reply that says
what was wrong, and the handler is not called, so handlers do not need to
re-check types. A call to a tool that does not exist gets a `-32602` error.

A tool with no arguments needs no schema:

```cpp
node.add_tool("reboot", "Restarts the device.", [] { schedule_reboot(); return "restarting"; });
```

For anything the builder does not cover, pass a JSON Schema object as a
`json::Value` instead.

## Handlers

A handler takes one of these argument lists:

| Signature | Use |
| --- | --- |
| `()` | A tool with no arguments |
| `(const mcp::ToolArgs&)` | The usual form |
| `(const mcp::RequestContext&, const mcp::ToolArgs&)` | Also needs the caller's `_meta`: its identity and capabilities |
| `(const mcp::RequestContext&, const mcp::json::Value&)` | The raw arguments object |

and returns either text (`const char*`, `std::string`, `mcp::String`) or a
`mcp::ToolResult`.

`ToolArgs` reads arguments with a fallback for optional ones: `has(name)`,
`get_bool`, `get_int`, `get_double`, `get_string` and `get(name)` for the raw
value.

## Results and failures

| Return | The caller sees |
| --- | --- |
| Text, or `ToolResult::text(...)` | A successful result with one text block |
| `ToolResult::error(message)` | A normal reply flagged as a tool error, with the message |
| A `ToolResult` you fill in | Several content blocks, or `structured_content` |

A tool that fails should return `ToolResult::error()`. That is different from
a JSON-RPC error: the call itself worked, and the caller can read the message
and react.

A `ToolResult` holds at most `MCP_MAX_CONTENT_BLOCKS` blocks, and the whole
reply must fit in `MCP_MAX_PAYLOAD_BYTES`. A reply that does not fit is sent
as an error instead of being cut.

## Why a tool can be refused

`add_tool()` returns an `AddToolResult`. It is false when the tool was not
added, and `error()` says why:

| Error | Meaning |
| --- | --- |
| `InvalidName` | The name breaks the rule above |
| `InvalidSchema` | The schema is not an object, or the builder ran out of room |
| `TextTooLong` | The description is longer than `MCP_MAX_DESCRIPTION_LEN` |
| `NoFreeSlot` | `MCP_MAX_TOOLS` tools are already registered |
| `ListTooLarge` | With this tool, the `tools/list` reply would exceed `MCP_MAX_PAYLOAD_BYTES` |
| `JsonMemoryFull` | Building the list ran out of JSON memory |

A refused tool is simply absent from the device, so always check the result.

## Starting

```cpp
if (const mcp::CatalogueResult started = node.start(); !started) {
    log("a list is too large to publish: %s", to_string(started.error()));
}
```

`start()` subscribes to the device's topics and publishes its presence,
capability and tools documents. Add tools before the MQTT client starts. To
add one later, do it on the node's message thread; the node republishes its
documents by itself.

## Handlers run on the message thread

A handler runs on the thread that delivers MQTT messages, and the next request
waits until it returns. Keep handlers short. For slow work, start it, return
at once, and offer a second tool to read the outcome.

Because requests are delivered at least once, a handler with a side effect may
see a duplicate if its reply was cached for less time than the duplicate took
to arrive. [How it works](../concepts/how-it-works.md#delivery) explains the
window.
