// SPDX-License-Identifier: Apache-2.0
#pragma once
// Core MCP vocabulary: the protocol version, reserved `_meta` keys, MCP error codes, and the implementation and
// capability types. MCP-specific names live under mcp::protocol only, never in jsonrpc or transport.

#include <cstdint>
#include <initializer_list>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "mcp/config.hpp"
#include "mcp/json/value.hpp"

namespace mcp::protocol {

/// The single MCP protocol revision this project supports; requests naming any other version are rejected.
constexpr const char* kProtocolVersion = "2026-07-28";

/**
 * Checks whether a protocol version is supported.
 * @param version The version a request names.
 * @return True only for kProtocolVersion.
 */
inline bool is_supported_protocol_version(std::string_view version) { return version == kProtocolVersion; }

/// Reserved `_meta` key names; request keys go in `params._meta`, serverInfo and subscriptionId in a result's.
namespace meta_key {
/// The MCP revision a request is made for; required.
constexpr const char* kProtocolVersion = "io.modelcontextprotocol/protocolVersion";
/// What the caller supports; required.
constexpr const char* kClientCapabilities = "io.modelcontextprotocol/clientCapabilities";
/// The caller's self-reported identity.
constexpr const char* kClientInfo = "io.modelcontextprotocol/clientInfo";
/// The log level the caller asks for.
constexpr const char* kLogLevel = "io.modelcontextprotocol/logLevel";
/// Set on a subscriptions/listen result to the request's id.
constexpr const char* kSubscriptionId = "io.modelcontextprotocol/subscriptionId";
/// The server's identity, stamped on every result.
constexpr const char* kServerInfo = "io.modelcontextprotocol/serverInfo";
/// A caller's progress token.
constexpr const char* kProgressToken = "progressToken";
/// W3C trace context: traceparent.
constexpr const char* kTraceparent = "traceparent";
/// W3C trace context: tracestate.
constexpr const char* kTracestate = "tracestate";
/// W3C trace context: baggage.
constexpr const char* kBaggage = "baggage";
}  // namespace meta_key

/// Error codes the MCP spec defines; -32020..-32099 is reserved for the spec, so never invent codes there.
namespace error_code {
/// A transport header disagrees with the request body; defined for HTTP and never sent over MQTT.
constexpr int HeaderMismatch = -32020;
/// The method needs a client capability the caller did not declare.
constexpr int MissingRequiredClientCapability = -32021;
/// The request names an MCP revision this server does not speak.
constexpr int UnsupportedProtocolVersion = -32022;
}  // namespace error_code

/// The `resultType` every result carries; a missing value on an inbound result means Complete.
enum class ResultType {
    Complete,
    InputRequired,
};

/// The wire name of a ResultType.
String to_string(ResultType type);

/// Whether a cacheable result may be shared with any reader (Public) or not (Private).
enum class CacheScope {
    Public,
    Private,
};

/// The wire name of a CacheScope.
String to_string(CacheScope scope);

/// The name and version a client or server reports about itself; self-reported, so never trust it for security.
struct Implementation {
    /// A machine-readable name.
    String name;
    /// The implementation's version.
    String version;
    /// Optional display name.
    std::optional<String> title;
    /// Optional text about the implementation.
    std::optional<String> description;
    /// Optional URL of the implementation's website.
    std::optional<String> website_url;
    /// Opaque Icon[] array, passed through unchanged.
    std::optional<json::Value> icons;
};

/// The JSON form of an Implementation.
json::Value to_json(const Implementation& impl);

/**
 * Reads an Implementation from JSON.
 * @param value The JSON object.
 * @return The implementation, or nullopt if `value` is not an object or lacks name or version.
 */
std::optional<Implementation> implementation_from_json(const json::Value& value);

/// A standard client capability that a method can require; each is one bit of a ClientCapabilitySet.
enum class ClientCapability : uint8_t {
    Experimental = 1U << 0U,
    Roots = 1U << 1U,
    Sampling = 1U << 2U,
    Elicitation = 1U << 3U,
    Extensions = 1U << 4U,
};

/// Every ClientCapability, in declaration order.
inline constexpr ClientCapability kAllClientCapabilities[] = {
    ClientCapability::Experimental, ClientCapability::Roots,      ClientCapability::Sampling,
    ClientCapability::Elicitation,  ClientCapability::Extensions,
};

/**
 * The capability's name as it appears in a clientCapabilities object.
 * @param capability The capability.
 * @return E.g. "elicitation".
 */
std::string_view to_string(ClientCapability capability);

/// A set of ClientCapability values, stored as one bit each.
class ClientCapabilitySet {
public:
    constexpr ClientCapabilitySet() = default;

    /**
     * A set holding the listed capabilities.
     * @param capabilities E.g. {ClientCapability::Elicitation}.
     */
    constexpr ClientCapabilitySet(
        std::initializer_list<ClientCapability> capabilities) {  // NOLINT(google-explicit-constructor)
        for (ClientCapability capability : capabilities) {
            insert(capability);
        }
    }

    /// Adds a capability to the set.
    constexpr void insert(ClientCapability capability) { bits_ |= static_cast<uint8_t>(capability); }
    /// True if the set holds `capability`.
    constexpr bool contains(ClientCapability capability) const {
        return (bits_ & static_cast<uint8_t>(capability)) != 0;
    }
    /// True if the set holds no capability.
    constexpr bool empty() const { return bits_ == 0; }

private:
    uint8_t bits_ = 0;
};

/// The capabilities a client declares; each entry is raw JSON, since only its presence is checked.
struct ClientCapabilities {
    /// Non-standard capabilities, as raw JSON.
    std::optional<json::Value> experimental;
    /// Deprecated upstream; round-tripped only.
    std::optional<json::Value> roots;
    /// Deprecated upstream; round-tripped only.
    std::optional<json::Value> sampling;
    /// The client can answer elicitation requests.
    std::optional<json::Value> elicitation;
    /// Declared extensions, as raw JSON.
    std::optional<json::Value> extensions;

    /**
     * Checks whether a capability is declared.
     * @param name The capability name, e.g. "elicitation".
     * @return True if declared, whatever its contents.
     */
    bool has(std::string_view name) const;

    /// True if `capability` is declared, whatever its contents.
    bool has(ClientCapability capability) const { return has(to_string(capability)); }
};

/// The capabilities a server declares; McpServer fills these in as tools, resources and prompts are installed.
struct ServerCapabilities {
    /// Non-standard capabilities, as raw JSON.
    std::optional<json::Value> experimental;
    /// Deprecated upstream; round-tripped only.
    std::optional<json::Value> logging;
    /// Argument completion; never set by this library.
    std::optional<json::Value> completions;
    /// Set by install_prompts().
    std::optional<json::Value> prompts;
    /// Set by install_resources().
    std::optional<json::Value> resources;
    /// Set by add_tool() and install_tools().
    std::optional<json::Value> tools;
    /// Declared extensions, as raw JSON.
    std::optional<json::Value> extensions;
};

/// The JSON form of ClientCapabilities.
json::Value to_json(const ClientCapabilities& caps);

/**
 * Reads ClientCapabilities from JSON.
 * @param value The JSON object; anything else gives empty capabilities.
 * @return The capabilities.
 */
ClientCapabilities client_capabilities_from_json(const json::Value& value);

/// The JSON form of ServerCapabilities.
json::Value to_json(const ServerCapabilities& caps);

}  // namespace mcp::protocol
