# SPDX-License-Identifier: Apache-2.0
# Sphinx configuration for the documentation site. Built by build.sh, which CI publishes to GitHub Pages.
import os
import pathlib
import sys

# build.sh stages the sources under build/site/src and passes the repository root here.
root = pathlib.Path(os.environ["MCP_ROOT"])
sys.path.insert(0, str(pathlib.Path(__file__).parent / "_ext"))

project = "mqtt-mcp-cpp"
author = "mqtt-mcp-cpp contributors"
copyright = "2026 Daniel Dafnis. Apache-2.0"
version_header = root / "include" / "mcp" / "version.hpp"
release = next(line.split('"')[1] for line in version_header.read_text().splitlines()
               if line.startswith("#define MCP_VERSION_STRING"))

extensions = ["myst_parser", "breathe", "mcpviz"]
source_suffix = {".md": "markdown", ".rst": "restructuredtext"}
myst_enable_extensions = ["colon_fence", "deflist", "substitution"]
myst_substitutions = {"release": release}
myst_heading_anchors = 3
# Files the site does not include stay plain links; build.sh points them at the repository.
suppress_warnings = ["myst.xref_missing", "myst.header", "misc.highlighting_failure"]

breathe_projects = {"mqtt-mcp-cpp": str(root / "build" / "doxygen" / "xml")}
breathe_default_project = "mqtt-mcp-cpp"
breathe_default_members = ("members",)

html_theme = "furo"
html_title = f"mqtt-mcp-cpp {release}"
html_static_path = ["_static"]
html_css_files = ["site.css"]
html_js_files = ["mermaid.min.js", "viz.js"]
html_theme_options = {
    "light_css_variables": {"color-brand-primary": "#1c5cab", "color-brand-content": "#1c5cab"},
    "dark_css_variables": {"color-brand-primary": "#6da7ec", "color-brand-content": "#6da7ec"},
}
exclude_patterns = ["_build", ".venv", "_ext"]
