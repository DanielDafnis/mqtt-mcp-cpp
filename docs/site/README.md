# Documentation site

A Sphinx site for the project: an introduction to the concept, guides, the
measurements with charts, the MQTT binding and the API reference from
Doxygen. The `Docs` workflow builds it on every push to `main` and
publishes it to GitHub Pages once Pages is turned on for the repository.

To build it locally:

```sh
docs/site/build.sh
xdg-open build/site/html/index.html
```

The first run needs network access: it creates `docs/site/.venv` from
`requirements.txt` and downloads Mermaid once, checking its checksum.
Doxygen comes from the system, or from a small Docker image the script
builds once (`mqtt-mcp-cpp-doxygen`). Later runs work offline.

- `index.md`, `concepts/`, `guides/`, `reference/` and `api/` are the site's
  own pages. The guides include the example sources directly, so they cannot
  drift from the code.
- `reference/limits.md` is filled in at build time from
  `include/mcp/config.hpp` and `Kconfig`.
- `_ext/mcpviz.py` adds the figure directives: `stat-tiles`, `bar-chart`,
  `meter-list` and `mermaid`. `_static/site.css` and `_static/viz.js` style
  them, with light and dark colours and a table view of every chart.
- `build.sh` copies the tracked documents the site includes (contributing,
  security, the binding) into `build/site/src`. Links to files the site does
  not include, such as source files and the decision records, are pointed at
  GitHub in that copy only.
- To change a dependency, edit `requirements.txt`, delete `.venv/` and build
  again.
