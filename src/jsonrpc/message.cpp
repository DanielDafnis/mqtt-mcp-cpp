// SPDX-License-Identifier: Apache-2.0
#include "mcp/jsonrpc/message.hpp"

#include <variant>

namespace mcp::jsonrpc {

namespace {

enum class IdShape { Missing, Null, Valid, Malformed };

// Reads the "id" field of a JSON-RPC object. `obj` must already be known
// to be a JSON object.
IdShape read_id_value(const std::optional<json::Value>& id_val, Id& out) {
    if (!id_val) {
        return IdShape::Missing;
    }
    if (id_val->is_null()) {
        return IdShape::Null;
    }
    if (id_val->is_integer()) {
        out = id_val->as_integer();
        return IdShape::Valid;
    }
    if (id_val->is_string()) {
        out = String(id_val->as_string());
        return IdShape::Valid;
    }
    return IdShape::Malformed;
}

IdShape read_id(const json::Value& obj, Id& out) { return read_id_value(obj.get("id"), out); }

// Builds an InvalidRequest error, keeping the id from `envelope` when one can be recovered.
ParsedMessage invalid(std::string_view message, const json::Value* envelope = nullptr) {
    ParsedMessage msg;
    msg.payload = Error{error_code::InvalidRequest, String(message), std::nullopt};
    if (envelope != nullptr) {
        Id recovered;
        if (read_id(*envelope, recovered) == IdShape::Valid) {
            msg.recovered_id = recovered;
        }
    }
    return msg;
}

constexpr const char* kExceedsCapacity = "message exceeds JSON capacity";

// Well-formed JSON can still be too big to hold. Its id takes little memory, so the requester can be told.
ParsedMessage capacity_error(std::string_view text) {
    ParsedMessage msg;
    msg.payload = Error{error_code::InvalidRequest, String(kExceedsCapacity), std::nullopt};
    Id recovered;
    if (read_id_value(json::Value::parse_member(text, "id"), recovered) == IdShape::Valid) {
        msg.recovered_id = recovered;
    }
    return msg;
}

json::Value id_to_json(const Id& id) {
    if (std::holds_alternative<int64_t>(id)) {
        return {std::get<int64_t>(id)};
    }
    if (std::holds_alternative<String>(id)) {
        return {std::string(std::get<String>(id))};
    }
    return {nullptr};
}

}  // namespace

bool dump_to_payload(const json::Value& v, Payload& out) {
    // The embedded profile writes straight into the buffer to avoid a heap string.
#ifdef MCP_PROFILE_EMBEDDED
    const size_t needed = v.dump_to(out.data_for_direct_write(), out.capacity());
    out.commit(needed);
    return !out.overflowed() && !v.overflowed();
#else
    out = v.dump();
    return out.size() <= MCP_MAX_PAYLOAD_BYTES && !v.overflowed();
#endif
}

namespace {

Payload dump_payload(const json::Value& v) {
    Payload out;
    dump_to_payload(v, out);
    return out;
}

}  // namespace

ParsedMessage parse_value(const json::Value& value) {
    if (!value.is_object()) {
        return invalid("JSON-RPC message must be a JSON object");
    }

    auto version = value.get("jsonrpc");
    if (!version || !version->is_string() || version->as_string() != "2.0") {
        return invalid("missing or invalid \"jsonrpc\" version", &value);
    }

    const bool has_method = value.contains("method");
    const bool has_result = value.contains("result");
    const bool has_error = value.contains("error");

    if (has_method) {
        auto method_val = value.get("method");
        if (!method_val || !method_val->is_string() || method_val->as_string().empty()) {
            return invalid("\"method\" must be a non-empty string", &value);
        }

        std::optional<json::Value> params;
        if (value.contains("params")) {
            auto params_val = value.get("params");
            if (!params_val || !(params_val->is_object() || params_val->is_array())) {
                return invalid("\"params\" must be an object or array", &value);
            }
            if (params_val->overflowed()) {
                return invalid(kExceedsCapacity, &value);
            }
            params = std::move(params_val);
        }

        Id id;
        const IdShape id_shape = read_id(value, id);
        if (id_shape == IdShape::Missing) {
            ParsedMessage msg;
            msg.payload = Notification{String(method_val->as_string()), std::move(params)};
            return msg;
        }
        if (id_shape != IdShape::Valid) {
            // Requests must have a string or number id; null or malformed ids are invalid.
            return invalid("request \"id\" must be a string or integer, not null", &value);
        }

        ParsedMessage msg;
        msg.payload = Request{std::move(id), String(method_val->as_string()), std::move(params)};
        return msg;
    }

    if (has_result || has_error) {
        if (has_result && has_error) {
            return invalid(R"(response must not contain both "result" and "error")", &value);
        }

        Id id;
        const IdShape id_shape = read_id(value, id);
        if (id_shape == IdShape::Malformed) {
            return invalid("\"id\" must be a string, integer, or null", &value);
        }
        // A missing or null id means the request's id couldn't be recovered, which an error response allows.

        Response response;
        response.id = (id_shape == IdShape::Valid) ? id : Id{};

        if (has_result) {
            response.result = value.get("result");
        } else {
            auto error_val = value.get("error");
            if (!error_val || !error_val->is_object()) {
                return invalid("\"error\" must be an object", &value);
            }
            auto code_val = error_val->get("code");
            auto message_val = error_val->get("message");
            if (!code_val || !code_val->is_integer() || !message_val || !message_val->is_string()) {
                return invalid(R"("error" must have an integer "code" and string "message")", &value);
            }
            Error err;
            err.code = static_cast<int>(code_val->as_integer());
            err.message.assign(message_val->as_string());
            err.data = error_val->get("data");
            response.error = std::move(err);
        }

        ParsedMessage msg;
        msg.payload = std::move(response);
        return msg;
    }

    return invalid(R"(message has neither "method" nor "result"/"error")", &value);
}

ParsedMessage parse(std::string_view text) {
    std::string error;
    bool out_of_memory = false;
    json::Value const value = json::Value::parse(text, &error, &out_of_memory);
    if (out_of_memory) {
        return capacity_error(text);
    }
    if (!error.empty()) {
        ParsedMessage msg;
        String detail("invalid JSON: ");
        detail += error;
        msg.payload = Error{error_code::ParseError, std::move(detail), std::nullopt};
        return msg;
    }
    return parse_value(value);
}

json::Value to_json(const Request& request) {
    json::Value obj = json::Value::make_object();
    obj.set("jsonrpc", json::Value("2.0"));
    obj.set("id", id_to_json(request.id));
    obj.set("method", json::Value(std::string(request.method)));
    if (request.params) {
        obj.set("params", *request.params);
    }
    return obj;
}

json::Value to_json(const Notification& notification) {
    json::Value obj = json::Value::make_object();
    obj.set("jsonrpc", json::Value("2.0"));
    obj.set("method", json::Value(std::string(notification.method)));
    if (notification.params) {
        obj.set("params", *notification.params);
    }
    return obj;
}

json::Value to_json(const Response& response) {
    json::Value obj = json::Value::make_object();
    obj.set("jsonrpc", json::Value("2.0"));
    obj.set("id", id_to_json(response.id));
    if (response.error) {
        json::Value err_obj = json::Value::make_object();
        err_obj.set("code", json::Value(static_cast<int64_t>(response.error->code)));
        err_obj.set("message", json::Value(std::string(response.error->message)));
        if (response.error->data) {
            err_obj.set("data", *response.error->data);
        }
        obj.set("error", err_obj);
    } else {
        obj.set("result", response.result ? *response.result : json::Value(nullptr));
    }
    return obj;
}

Payload serialize(const Request& request) { return dump_payload(to_json(request)); }

Payload serialize(const Notification& notification) { return dump_payload(to_json(notification)); }

Payload serialize(const Response& response) { return dump_payload(to_json(response)); }

bool serialize_to(const Request& request, Payload& out) { return dump_to_payload(to_json(request), out); }

bool serialize_to(const Notification& notification, Payload& out) {
    return dump_to_payload(to_json(notification), out);
}

bool serialize_to(const Response& response, Payload& out) { return dump_to_payload(to_json(response), out); }

}  // namespace mcp::jsonrpc
