# ADR-0032: Return every refusal as a result the caller must read

- **Status:** Accepted
- **Date:** 2026-11-13
- **Related:** ADR-0019, ADR-0024, ADR-0027, ADR-0030, `include/mcp/node/mcp_server.hpp`,
  `include/mcp/node/mcp_node.hpp`, `include/mcp/protocol/tool_registry.hpp`, `src/node/mcp_server.cpp`,
  `src/node/mcp_node.cpp`

## Context

ADR-0019 refuses what does not fit, and ADR-0027 made `add_tool()` say why.
Three gaps remained:

- **A refusal could be ignored.** `AddToolResult` could be dropped without
  a warning, and every example dropped it. An ignored refusal is how a tool
  goes missing with no message. The same was true of `call_tool()`: when it
  returns `false` for a bad target or bad arguments, the callback never
  runs.
- **Resource and prompt lists were not checked.** `add_tool()` refuses a
  tool whose `tools/list` reply would not fit `MCP_MAX_PAYLOAD_BYTES`.
  `ResourceRegistry` and `PromptRegistry` are owned by the application and
  only know their own table sizes, so a list could grow past a reply. The
  same held for a tool registry passed to `install_tools()`.
- **An oversized list cleared its retained topic.** The document builder
  publishes an empty payload when a document does not fit (ADR-0024), and
  an empty retained payload clears the topic (ADR-0030). A peer saw the
  catalogue disappear, and the device was told nothing.

Adding `[[nodiscard]]` after a first release would break every user who
builds with `-Werror`, so this is decided before one.

## Decision

- **`AddToolResult` is `[[nodiscard]]`**, on the class, so every function
  that returns it warns when the result is dropped.
- **`call_tool()` and `call()` are `[[nodiscard]]`** on `McpNode` and
  `McpClient`, and so are `register_resource()`, `register_template()` and
  `register_prompt()`.
- **`node::CatalogueResult` reports a list that does not fit.** It is one
  byte, `[[nodiscard]]`, and shaped like `AddToolResult`. Its
  `CatalogueError` names the list: `ToolsListTooLarge`,
  `ResourcesListTooLarge`, `ResourceTemplatesListTooLarge` or
  `PromptsListTooLarge`. Running out of JSON memory while building a list
  counts as too large.
- **The check runs where the server meets a registry.**
  `McpServer::install_tools()`, `install_resources()` and
  `install_prompts()` build the list reply and refuse a registry whose
  reply does not fit: nothing is installed and no capability is declared.
  `check_tools()`, `check_resources()` and `check_prompts()` repeat the
  check for a registry that changed after it was installed. All of them
  share one private `reply_fits()`, which `add_tool()` uses too.
- **`McpNode::publish_capabilities()` and `start()` return the result.**
  Each installed list is checked before its document is built. A list that
  does not fit is not published, so the document already on the broker
  stays. Lists that fit are still published, and the first failure is the
  one returned.
- **`add_tool()` still returns only the tool's own result.** After
  `start()` it republishes the documents, and a different list that no
  longer fits is not that tool's failure.

## Alternatives considered

- **Check inside `register_resource()` and `register_prompt()`.** A
  registry does not know the server's identity stamp or the reply
  envelope, so it cannot compute the size that matters. Giving it a
  pointer back to the server would tie the two together.
- **An owning `add_resource()`/`add_prompt()` API on the node, like
  `add_tool()`.** It would check every change, but it is a second way to
  serve resources beside the registries (ADR-0016), for a case most
  devices never reach.
- **Keep clearing the topic and only report it.** A peer that reads the
  retained document then loses a catalogue that the device still partly
  serves, and learns nothing about why.
- **Leave `start()` returning `void`.** A registry that grew between
  `install_*()` and `start()` would then be dropped silently, which is the
  case this decision exists to remove.
- **`[[nodiscard]]` on functions instead of the classes.** One function
  added later without it would reopen the gap.

## Consequences

- An application that ignores a result gets a compiler warning, and an
  error under `-Werror`. `node.start();` becomes
  `if (!node.start()) { ... }`.
- After an oversized change, peers keep seeing the previous document
  until the application shrinks the registry and publishes again, or the
  document's TTL expires. The live `resources/list`, `prompts/list` or
  `tools/list` reply is an error (`-32603`) in the meantime, because the
  handlers read the registry directly. The retained document and the live
  reply therefore disagree until the application acts on the result.
- `publish_capabilities()` builds each installed list twice: once to
  check the reply and once for the document. It runs only when a
  catalogue changes.
- The checks serialize into the server's reply buffer, as `add_tool()`
  already does, so the threading rule of ADR-0031 covers them.
- The results are returned in a register, like `bool`: no stack or RAM is
  added.
- Reversing this means removing the attributes and returning `void`
  again, which no caller that reads the results would notice.
