# Contributing to mqtt-mcp-cpp

Thanks for taking a look! This is a small project with one maintainer, so
every bug report, fix, test and port genuinely helps. This page is short on
purpose. If anything here is unclear, open an issue and ask; there are no
silly questions.

## AI-assisted contributions are welcome

You're welcome to use AI tools (Copilot, Claude, ChatGPT, ...) to write code,
tests or docs. A lot of this project was built that way. There is one rule:
**a human has to review and validate everything before it's submitted.** In
practice that means:

- You've read every line you're submitting and can explain what it does.
- You've built it and run the tests yourself. Please don't send code you
  haven't run.
- If it touches MCP, MQTT or JSON-RPC behavior, you've checked it against the
  actual spec, not just the AI's summary of it. AI tools often remember an
  older MCP revision; this project targets **MCP 2026-07-28**.

You don't need to mark which parts an AI wrote. Once you submit it, it's your
contribution like any other. [AGENTS.md](AGENTS.md) describes the architecture
and rules in a form your AI tool can read too.

## Before you start

Every pull request is linked to an issue: find an existing one or open a new
one (there are templates for bugs, features and port requests), then put
`Closes #123` in your PR description.

For anything bigger than a small fix, like a new feature, a new port, or a
change to a public header in `include/` or to the MQTT wire format, please
describe what you're planning in the issue first. That way we can agree on
the direction before you spend time on it.

## Testing

- Every pull request must pass the full test suite before it can be merged.
- New behavior gets its own tests, written as part of the same PR. If it
  changes what goes over the wire, the test should check the exact bytes.
- A bug fix should come with a test that fails without the fix.
- A check of the MQTT binding goes in `tests/conformance/` and is written
  `MCP_CONFORM("B4.2", ...)` with the item it checks. The
  `conformance_coverage` test fails if a binding item has no such check.

## A few rules worth knowing

The core library has to run on microcontrollers, which brings some
constraints that aren't obvious at first:

- **No exceptions or RTTI** (`throw`, `dynamic_cast`, `typeid`) in core code,
  meaning anything outside `src/port/`. Return errors instead
  (`std::optional`, `LocalFailure`).
- **Headers in `include/` never name a JSON or MQTT library** (`nlohmann`,
  `ArduinoJson`, `paho`, ...). Only a port's own header in `src/port/` may.
- **No per-peer state.** MCP 2026-07-28 is stateless, so no table keyed by
  device or client.
- **Don't invent error codes** in the `-32000` to `-32099` range; it's
  reserved for legacy use and the MCP spec. Use the standard JSON-RPC codes
  or the few MCP defines (`protocol::error_code`).

The full list, and the reasoning behind it, is in AGENTS.md's "Hard rules".
Changes to a public header, the wire format or a dependency usually come with
a short [ADR](docs/adr/). If you're not sure whether yours needs one, just
ask in the PR.

## Style

- Format with `clang-format` (the repo has a `.clang-format`).
- Keep comments short: plain `//`, at most 3 lines. Public functions in
  `include/` get a brief Doxygen comment; the existing headers show the shape.

## Commits and pull requests

- Keep each PR focused on one thing.
- In commit messages, explain *why*, not just what.
- In the PR description, say what changed, why, and how you tested it.

## License

Contributions are licensed under [Apache-2.0](LICENSE), like the rest of the
project. New source files start with `// SPDX-License-Identifier: Apache-2.0`.
