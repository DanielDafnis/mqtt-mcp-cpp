# ADR-0025: Refuse a tool whose input schema is incomplete or not an object

- **Status:** Accepted
- **Date:** 2026-11-11
- **Related:** ADR-0019, ADR-0021, `include/mcp/protocol/schema.hpp`, `src/protocol/schema.cpp`,
  `src/protocol/tool_registry.cpp`

## Context

`SchemaBuilder` keeps the names of required properties in a
`Vector<String, MCP_MAX_SCHEMA_PROPERTIES>`. In the embedded profile that
vector refuses a name past its capacity, and a `String` cuts a name past
`MCP_MAX_TOPIC_LEN`. `required()` ignored both failures but still added the
property. The tool then advertised a schema that accepts calls without that
argument, and `tools/call` let them through to a handler that expects it.
That is the silent loosening ADR-0019 rules out.

Separately, nothing checked that a tool's `input_schema` is a JSON object, which
MCP requires. A `Tool` with no schema was listed as `"inputSchema": null`.

## Decision

- `SchemaBuilder::required()` marks the builder as overflowed instead of
  dropping or cutting a name, in both profiles. `overflowed()` reports it, and
  `build()` then returns null.
- `ToolRegistry::register_tool()` refuses a tool whose `input_schema` is not an
  object. So every `add_tool()` overload refuses an overflowed builder with
  `AddToolError::InvalidSchema` (ADR-0027), whichever path the schema took.

## Alternatives considered

- **Check `overflowed()` only in the `SchemaBuilder` overload of `add_tool()`.**
  A caller who calls `build()` and passes the JSON would bypass it.
- **Grow the limit.** It moves the edge without removing the silent failure.

## Consequences

- A schema either matches what was declared or the tool is not registered.
- `build()` can return null, so code that calls it directly must check
  `overflowed()` or the result.
- The hosted profile now enforces `MCP_MAX_SCHEMA_PROPERTIES` too, so the two
  profiles accept the same schemas.
