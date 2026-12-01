#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
# Builds the documentation site into build/site/html; open build/site/html/index.html. CI runs this and
# publishes the result to GitHub Pages. Needs Python 3 and Doxygen (or Docker, to run Doxygen in a container).
# The first run creates docs/site/.venv and downloads Mermaid once, so it needs network access.
set -euo pipefail
root="$(cd "$(dirname "$0")/../.." && pwd)"
site="$root/docs/site"
stage="$root/build/site/src"
mermaid_version=10.9.3
mermaid_sha256=5a8ec91820bd55afef049068489369910e5d6ce70c8103952f27e29d3e76e8bc
cd "$root"

if [ ! -x "$site/.venv/bin/sphinx-build" ]; then
    python3 -m venv "$site/.venv"
    "$site/.venv/bin/pip" install -q -r "$site/requirements.txt"
fi
mermaid="$site/.venv/mermaid-$mermaid_version.min.js"
if [ ! -s "$mermaid" ]; then
    curl -fsSL "https://cdn.jsdelivr.net/npm/mermaid@$mermaid_version/dist/mermaid.min.js" -o "$mermaid"
fi
# The script is served to every reader of the site, so a download that is not the expected file stops the build.
if ! echo "$mermaid_sha256  $mermaid" | sha256sum --check --status; then
    echo "mermaid-$mermaid_version.min.js does not match its expected checksum" >&2
    rm -f "$mermaid"
    exit 1
fi

# The API reference comes from Doxygen's XML. Doxygen does not create the parent of its output directory.
mkdir -p "$root/build"
if command -v doxygen >/dev/null; then
    doxygen
elif command -v docker >/dev/null; then
    image=mqtt-mcp-cpp-doxygen
    if ! docker image inspect "$image" >/dev/null 2>&1; then
        printf 'FROM ubuntu:24.04\nRUN apt-get update -qq && apt-get install -y -qq doxygen && rm -rf /var/lib/apt/lists/*\n' \
            | docker build -q -t "$image" - >/dev/null
    fi
    docker run --rm -u "$(id -u):$(id -g)" -v "$root:/src" -w /src "$image" doxygen
else
    echo "Install Doxygen (or Docker) to build the API reference" >&2
    exit 1
fi

# The site's own pages, plus the tracked documents and examples they include. The tracked Markdown keeps its
# paths, so the links between those files work as they do on GitHub.
rm -rf "$stage"
mkdir -p "$stage/docs/architecture" "$stage/_static"
cp -r "$site/conf.py" "$site/index.md" "$site/_ext" "$site/api" "$site/concepts" "$site/guides" \
    "$site/reference" "$stage/"
cp "$site/_static/"* "$stage/_static/"
cp "$mermaid" "$stage/_static/mermaid.min.js"
cp CONTRIBUTING.md SECURITY.md "$stage/"
cp docs/architecture/mqtt-binding.md "$stage/docs/architecture/"
cp -r examples "$stage/examples"
find "$stage/examples" \( -name managed_components -o -name build -o -name 'sdkconfig' -o -name '*.lock' \) -prune \
    -exec rm -rf {} +

"$site/.venv/bin/python" - "$stage" "$root" <<'PYEOF'
import pathlib, re, sys
stage, root = pathlib.Path(sys.argv[1]), pathlib.Path(sys.argv[2])

# reference/limits.md: every compile-time limit, from config.hpp's own comments and Kconfig's defaults.
config = (root / "include/mcp/config.hpp").read_text()
kconfig = (root / "Kconfig").read_text()
esp_defaults = dict(re.findall(r"config (MCP_\w+)\n(?:(?!\n\s*config ).)*?default (\d+)", kconfig, re.S))
rows = []
for comment, name, value in re.findall(r"((?:^///.*\n)+)#define (MCP_\w+) (\d+)", config, re.M):
    text = " ".join(line[3:].strip() for line in comment.splitlines()).replace("|", "\\|")
    rows.append(f"| `{name}` | {int(value):,} | {int(esp_defaults[name]):,} | {text} |" if name in esp_defaults
                else f"| `{name}` | {int(value):,} | | {text} |")
page = stage / "reference/limits.md"
page.write_text(page.read_text().replace("<!-- LIMITS -->",
    "| Limit | Host default | ESP-IDF default | What it bounds |\n| --- | --: | --: | --- |\n" + "\n".join(rows)))

# A link to a file the site does not include (source, an ADR, a directory) points at the repository instead.
repo = "https://github.com/DanielDafnis/mqtt-mcp-cpp/blob/main/"
link = re.compile(r'\]\((?!https?:|#|mailto:)([^)\s#]+)(#[^)]*)?\)')
for page in stage.rglob("*.md"):
    if page.parts[len(stage.parts)] in ("api", "examples"):
        continue
    def rewrite(match):
        target = (page.parent / match.group(1)).resolve()
        if target.suffix == ".md" and target.exists():
            return match.group(0)
        try:
            relative = target.relative_to(stage.resolve()).as_posix()
        except ValueError:
            return match.group(0)
        return "](" + repo + relative + (match.group(2) or "") + ")"
    page.write_text(link.sub(rewrite, page.read_text()))
PYEOF

rm -rf "$root/build/site/html"
MCP_ROOT="$root" "$site/.venv/bin/sphinx-build" -q -b html "$stage" "$root/build/site/html"
echo "Built $root/build/site/html/index.html"
