# ADR-0003: Hide the JSON library behind `json::Value`, chosen at build time

- **Status:** Accepted
- **Date:** 2026-11-04
- **Related:** `include/mcp/json/value.hpp`, `src/json/value_nlohmann.cpp`, `src/json/value_arduinojson.cpp`

## Context

nlohmann::json is convenient on a PC but too heavy for a microcontroller,
where ArduinoJson is the usual choice. If public types exposed either one,
switching would mean rewriting the core and every application.

## Decision

All JSON in the project goes through one opaque class, `mcp::json::Value`.
Its header names no library: the state sits behind a pimpl
(`struct Impl; std::unique_ptr<Impl> impl_`), and each backend's `.cpp`
defines `Impl` around its own document type.

The backend is chosen at build time with `MCP_JSON_BACKEND=nlohmann`
(default) or `arduinojson`. Exactly one `value_*.cpp` is compiled. The
ESP-IDF component always uses ArduinoJson.

The API is small and safe on untrusted input: typed `is_*`/`as_*`
accessors, `get()` returning `std::optional`, `set()`, `push_back()`,
`key_at()`, `parse()` (which never throws), and `dump_to()` into a caller's
buffer. Copies are deep.

## Alternatives considered

- **Template the core on the JSON type.** Every header would become a
  template and compile times and binary size would grow.
- **A virtual JSON interface.** It costs a virtual call per access and
  needs RTTI-free downcasts to reach backend internals.

## Consequences

- Swapping the backend changes no source outside `src/json/`.
- Every `get()` and `at()` returns a deep copy, and every value owns its
  own document, so JSON-heavy paths copy more than a native API would.
  One shared document per request would need a different API.
- `keys()` and `dump()` allocate; embedded code uses `key_at()` and
  `dump_to()`.
