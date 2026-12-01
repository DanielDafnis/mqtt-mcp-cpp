# ADR-0016: Make resources and prompts optional, registry-based feature groups

- **Status:** Accepted
- **Date:** 2026-11-04
- **Related:** `include/mcp/protocol/resource_registry.hpp`, `include/mcp/protocol/prompt_registry.hpp`, `CMakeLists.txt`

## Context

Most mesh devices only serve tools. Resources and prompts add code and
fixed-capacity storage that such devices would pay for under the embedded
profile.

## Decision

`MCP_ENABLE_RESOURCES` and `MCP_ENABLE_PROMPTS` (CMake options, and
Kconfig options on ESP-IDF; both on by default) compile in
`protocol::ResourceRegistry` and `protocol::PromptRegistry`. They work
like `ToolRegistry`: register entries with handlers, then call
`McpServer::install_resources()` or `install_prompts()` to register the
methods.

- Resources: `resources/list`, `resources/read` and
  `resources/templates/list`. URI templates match by their literal prefix
  before the first `{`. A template starting with `{` is rejected because
  it would match everything.
- Prompts: `prompts/list` and `prompts/get`. `prompts/get` is not
  cacheable.
- Both declare `listChanged: false`, and resources also declare
  `subscribe: false`, since nothing republishes them (ADR-0015).

## Alternatives considered

- **Always compile them in.** This costs flash and RAM on tools-only
  devices.

## Consequences

- A tools-only device turns both off and saves the code and buffers.
- Their bounds (`MCP_MAX_RESOURCES`, `MCP_MAX_PROMPTS`,
  `MCP_MAX_RESOURCE_TEXT_BYTES`, ...) apply only when they are enabled.
- The binding's conformance checklist has no items for these methods yet.
