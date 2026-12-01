# ADR-0017: Pass publish payloads as views into buffers their builders own

- **Status:** Accepted
- **Date:** 2026-11-04
- **Related:** `include/mcp/transport/transport.hpp`

## Context

Under the embedded profile, a `Payload` is a fixed buffer of
`MCP_MAX_PAYLOAD_BYTES`. If `MqttPublish` owned one, every publish
returned by value would put several kilobytes on the stack, and several
nested copies would overflow an RTOS task's stack.

## Decision

`MqttPublish::payload` is a `std::string_view` and owns nothing. Whoever
builds a publish serializes into a `Payload` it owns, and the view points
into that buffer:

- `McpServer` has `reply_payload_`; a cache hit points into the reply
  cache instead.
- `McpClient` has `request_payload_`.
- `McpNode` has `document_payload_`.
- Free functions such as `presence_online()` and `capability_document()`
  take the buffer as a parameter.

The view must stay valid until `publish()` returns. Ports and
`ConnectionManager` copy whatever they keep. Inbound `MqttMessage` still
owns its payload.

## Alternatives considered

- **An owning payload in `MqttPublish`.** This is the stack cost described
  above.
- **Heap-allocated payloads.** This breaks the no-allocation rule of the
  embedded profile.

## Consequences

- A request costs about one payload buffer per role instead of one per
  copy.
- Lifetimes are the caller's responsibility: a returned publish is valid
  only until its owner's next call (documented on each function).
