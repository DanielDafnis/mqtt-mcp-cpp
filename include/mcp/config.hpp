// SPDX-License-Identifier: Apache-2.0
#pragma once
// Compile-time limits on every bounded container; override any of them with -D. Going past a limit is
// rejected or reported, and never allocates beyond it.

#ifndef MCP_MAX_PAYLOAD_BYTES
/// Largest inbound MQTT payload parsed (bigger requests get -32600); also sent to the broker as max packet size.
#define MCP_MAX_PAYLOAD_BYTES 8192
#endif

#ifndef MCP_MAX_TOPIC_LEN
/// Longest MQTT topic built or accepted; also the capacity of mcp::String in the embedded profile.
#define MCP_MAX_TOPIC_LEN 256
#endif

#ifndef MCP_MAX_DESCRIPTION_LEN
/// Longest tool description (the capacity of mcp::Text in the embedded profile); longer ones are rejected.
#define MCP_MAX_DESCRIPTION_LEN 1024
#endif

#ifndef MCP_MAX_PENDING_REQUESTS
/// Most outgoing requests awaiting a reply at once; past this a call fails with LocalFailure::CapacityExceeded.
#define MCP_MAX_PENDING_REQUESTS 64
#endif

#ifndef MCP_MAX_TOOLS
/// Most distinct tools one ToolRegistry holds; replacing an existing tool still works at the limit.
#define MCP_MAX_TOOLS 64
#endif

#ifndef MCP_MAX_PROMPTS
/// Most distinct prompts one PromptRegistry holds.
#define MCP_MAX_PROMPTS 32
#endif

#ifndef MCP_MAX_RESOURCES
/// Most distinct resources one ResourceRegistry holds.
#define MCP_MAX_RESOURCES 32
#endif

#ifndef MCP_MAX_RESOURCE_TEMPLATES
/// Most URI templates one ResourceRegistry holds.
#define MCP_MAX_RESOURCE_TEMPLATES 8
#endif

#ifndef MCP_MAX_CONTENT_BLOCKS
/// Most content blocks in one tool result; a larger result is replaced by an error result.
#define MCP_MAX_CONTENT_BLOCKS 8
#endif

#ifndef MCP_MAX_PROMPT_MESSAGES
/// Most messages in one prompt result; prompts/get fails with -32603 past this.
#define MCP_MAX_PROMPT_MESSAGES 8
#endif

#ifndef MCP_MAX_PROMPT_ARGUMENTS
/// Most declared arguments on one prompt; register_prompt() rejects more.
#define MCP_MAX_PROMPT_ARGUMENTS 8
#endif

#ifndef MCP_MAX_RESOURCE_CONTENTS
/// Most contents entries in one resource read; resources/read fails with -32603 past this.
#define MCP_MAX_RESOURCE_CONTENTS 4
#endif

#ifndef MCP_MAX_RESOURCE_TEXT_BYTES
/// Largest text or blob in one resource contents entry (the capacity of mcp::ResourceText).
#define MCP_MAX_RESOURCE_TEXT_BYTES 512
#endif

#ifndef MCP_MAX_METHODS
/// Most request methods, and separately most notification methods, one Dispatcher holds.
#define MCP_MAX_METHODS 32
#endif

#ifndef MCP_MAX_METHOD_NAME_LEN
/// Longest method name a Dispatcher registers; the longest one this project defines is 36 characters.
#define MCP_MAX_METHOD_NAME_LEN 64
#endif

#ifndef MCP_MAX_USER_PROPERTIES
/// Most MQTT 5 user properties per message; ports read at most this many from an inbound message.
#define MCP_MAX_USER_PROPERTIES 8
#endif

#ifndef MCP_MAX_USER_PROPERTY_BYTES
/// Bytes one message's user properties are packed into, counting a NUL character after each name and value.
#define MCP_MAX_USER_PROPERTY_BYTES 512
#endif

#ifndef MCP_MAX_TRACKED_FILTERS
/// Most subscriptions ConnectionManager remembers for replay after a reconnect.
#define MCP_MAX_TRACKED_FILTERS 64
#endif

#ifdef MCP_MAX_CONNECT_PUBLISHES
#error "MCP_MAX_CONNECT_PUBLISHES was replaced by MCP_CONNECT_PUBLISH_BYTES (ConnectionManager's store in bytes)"
#endif

#ifndef MCP_CONNECT_PUBLISH_BYTES
/// Bytes ConnectionManager keeps retained publishes in for replay; each takes only its own size.
#define MCP_CONNECT_PUBLISH_BYTES 16384
#endif

#ifdef MCP_MAX_DEDUP_ENTRIES
#error "MCP_MAX_DEDUP_ENTRIES was replaced by MCP_DEDUP_WINDOW_BYTES (DedupWindow's size in bytes)"
#endif

#ifndef MCP_DEDUP_WINDOW_BYTES
/// Bytes DedupWindow stores replies in, for detecting repeated requests; each reply takes only its own size.
#define MCP_DEDUP_WINDOW_BYTES 16384
#endif

#ifndef MCP_JSON_VALUE_POOL
/// Values the ArduinoJson backend keeps state for in a fixed pool; more use the heap, counted by pool_stats().
#define MCP_JSON_VALUE_POOL 96
#endif

#ifndef MCP_JSON_CHUNK_POOL
/// 512-byte arena chunks the ArduinoJson backend keeps in a fixed pool; more use the heap, counted by pool_stats().
#define MCP_JSON_CHUNK_POOL 48
#endif

#ifndef MCP_MAX_SCHEMA_PROPERTIES
/// Most required properties in one SchemaBuilder, and most values in one enum_schema().
#define MCP_MAX_SCHEMA_PROPERTIES 32
#endif

#ifndef MCP_MAX_RESOURCE_SUBSCRIPTIONS
/// Most resource URIs read from one subscriptions/listen request; extra entries are ignored.
#define MCP_MAX_RESOURCE_SUBSCRIPTIONS 8
#endif

#ifdef MCP_MAX_REQUIRED_CAPABILITIES
#error "MCP_MAX_REQUIRED_CAPABILITIES was removed: a method's required capabilities are now a bitmask"
#endif

// Container aliases used by every public header: the STL types by default, or fixed-capacity types with no
// heap use under MCP_PROFILE_EMBEDDED. String holds topic-sized text, Payload a full MQTT message.
#ifdef MCP_PROFILE_EMBEDDED

#include <cstddef>
#include <functional>

#include "mcp/detail/inplace_function.hpp"
#include "mcp/detail/static_map.hpp"
#include "mcp/detail/static_string.hpp"
#include "mcp/detail/static_vector.hpp"

namespace mcp {

/// Topic-sized text: up to MCP_MAX_TOPIC_LEN characters, truncated beyond that.
using String = detail::static_string<MCP_MAX_TOPIC_LEN>;
/// A full MQTT payload: up to MCP_MAX_PAYLOAD_BYTES.
using Payload = detail::static_string<MCP_MAX_PAYLOAD_BYTES>;
/// Descriptive text, such as a tool description: up to MCP_MAX_DESCRIPTION_LEN characters.
using Text = detail::static_string<MCP_MAX_DESCRIPTION_LEN>;
/// The text or blob of one resource contents entry: up to MCP_MAX_RESOURCE_TEXT_BYTES.
using ResourceText = detail::static_string<MCP_MAX_RESOURCE_TEXT_BYTES>;

/// A vector holding at most N elements, stored inline.
template <class T, std::size_t N>
using Vector = detail::static_vector<T, N>;

/// A map holding at most N entries, searched linearly; Hash is unused but keeps std::unordered_map's signature.
template <class Key, class T, std::size_t N, class Hash = std::hash<Key>, class KeyEqual = std::equal_to<Key>>
using Map = detail::static_map<Key, T, N, KeyEqual>;

/// A callable stored inline; one larger than StorageSize bytes fails to compile instead of using the heap.
template <class Signature, std::size_t StorageSize = 64>
using Function = detail::inplace_function<Signature, StorageSize>;

}  // namespace mcp

#else  // MCP_PROFILE_HOSTED (default)

#include <functional>
#include <string>
#include <unordered_map>
#include <vector>

namespace mcp {

/// Topic-sized text (a plain std::string in the hosted profile).
using String = std::string;
/// A full MQTT payload (a plain std::string in the hosted profile).
using Payload = std::string;
/// Descriptive text, such as a tool description (a plain std::string in the hosted profile).
using Text = std::string;
/// The text or blob of one resource contents entry (a plain std::string in the hosted profile).
using ResourceText = std::string;

/// A std::vector; N is ignored here but keeps each call site's embedded bound visible.
template <class T, std::size_t N>
using Vector = std::vector<T>;

/// A std::unordered_map; N is ignored here but keeps each call site's embedded bound visible.
template <class Key, class T, std::size_t N, class Hash = std::hash<Key>, class KeyEqual = std::equal_to<Key>>
using Map = std::unordered_map<Key, T, Hash, KeyEqual>;

/// A std::function; StorageSize is ignored here but limits the callable's size in the embedded profile.
template <class Signature, std::size_t StorageSize = 64>
using Function = std::function<Signature>;

}  // namespace mcp

#endif
