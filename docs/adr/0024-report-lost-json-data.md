# ADR-0024: Report JSON memory exhaustion through the value, and refuse replies that do not fit

- **Status:** Accepted
- **Date:** 2026-11-06
- **Related:** `include/mcp/json/value.hpp`, `src/json/value_arduinojson.cpp`, `src/jsonrpc/message.cpp`, `src/node/mcp_server.cpp`

## Context

ADR-0019 refuses what does not fit, but one path did not. When a
`json::Value` runs out of memory, ArduinoJson leaves the value null and
sets a flag on that one document. A copy does not inherit the flag, and a
reply is copied several times on its way out. A large tool result was
therefore published as a success with no text and no error. A well-formed
request could also be too large for the parser even within
`MCP_MAX_PAYLOAD_BYTES`, because a parse needs more memory than the text is
long, and the caller then only saw a timeout. Separately,
`McpServer` ignored `serialize_to()`'s result, so a reply that outgrew the
payload buffer once escaped was published as cut-off JSON.

## Decision

- `json::Value::overflowed()` reports that a value, or anything copied into
  it, lost data. The ArduinoJson backend keeps a flag in its pooled state and
  every write and copy carries it along. The nlohmann backend returns false.
- `dump_to_payload()` and `serialize_to()` return false for a value that
  lost data, as well as for text past `MCP_MAX_PAYLOAD_BYTES`.
- `json::Value::parse()` reports whether a failure was lack of memory. For
  those failures `jsonrpc::parse()` reads only the id with
  `Value::parse_member()`, which skips everything else without storing it, and
  the server answers `-32600` with that id. A failure caused by bad syntax has
  no such path and is still dropped, as binding B3.2 requires.
- When a reply cannot be serialized whole, `McpServer` sends a JSON-RPC
  `-32603` error with the request's id instead. This applies in both
  profiles, so a hosted server no longer sends a reply past the limit. The
  error is cached like any reply.

- `add_tool()` returns false when the tools/list reply would not fit with the
  new tool, and the registry is left unchanged. If a retained document still
  cannot be built whole, as with a registry passed to `install_tools()`, an
  empty payload clears the topic instead of publishing a shorter list.
- `RequestCorrelator::build_publish()` returns nullopt for a request that
  lost data or does not fit. The call resolves with `CapacityExceeded` and
  nothing is sent, so a peer never runs a tool on incomplete arguments.
- A client that receives a reply it cannot use, but whose id it can read,
  resolves that call at once with `MalformedReply` instead of at its timeout.

## Alternatives considered

- **An `isError` tool result.** It matches how too many content blocks are
  reported, but exists only for `tools/call`, not for `tools/list` and others.
- **Check for loss at each step that builds a reply.** Many call sites build
  values, and any of them missed would bring the silent loss back.
- **Try to read the id after every parse failure.** The filtered parse is
  lenient about what it skips, so some malformed JSON would get a reply.
- **Write the tools document straight to text.** More tools would fit, but it
  would need JSON output code that has to stay identical to `to_json()`.
- **Have `set()` and `push_back()` return an error.** It changes every caller,
  and constructors could still not report one.

## Consequences

- A caller gets either the whole reply or an error, never a partial success.
- The tool has already run when its reply is refused, so the error does not
  mean nothing happened. The cache stops a redelivery from running it again.
- The flag is conservative: a child read from a damaged value also reports
  loss, and it clears only when the value is reassigned.
- The tool limit depends on the size of the tools, not only on
  `MCP_MAX_TOOLS`, so an application should check what `add_tool()` returns.
- Other callers of these functions must check the result themselves.
