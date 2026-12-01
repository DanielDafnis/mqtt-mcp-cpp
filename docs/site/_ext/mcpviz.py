# SPDX-License-Identifier: Apache-2.0
"""Directives for the site's figures: stat tiles, bar charts, meter lists and Mermaid diagrams.

Each chart is plain HTML styled by _static/site.css; _static/viz.js adds the hover and focus tooltips. Rows are
written as "label | value | ..." lines in the directive body.
"""
import html

from docutils import nodes
from docutils.parsers.rst import Directive, directives


def _rows(content):
    return [[cell.strip() for cell in line.split("|")] for line in content if line.strip()]


def _number(text):
    return float(text.replace(",", ""))


def _figure(title, subtitle, body, table, kind):
    head = f'<div class="viz-title">{html.escape(title)}</div>' if title else ""
    if subtitle:
        head += f'<div class="viz-subtitle">{html.escape(subtitle)}</div>'
    details = f'<details class="viz-table"><summary>Show as a table</summary>{table}</details>' if table else ""
    return nodes.raw("", f'<figure class="viz viz-{kind}">{head}{body}{details}</figure>', format="html")


def _table(header, rows):
    cells = "".join(f"<th>{html.escape(h)}</th>" for h in header)
    body = "".join("<tr>" + "".join(f"<td>{html.escape(c)}</td>" for c in row) + "</tr>" for row in rows)
    return f"<table><thead><tr>{cells}</tr></thead><tbody>{body}</tbody></table>"


class StatTiles(Directive):
    """value | label | note"""
    has_content = True

    def run(self):
        tiles = ""
        for row in _rows(self.content):
            value, label = row[0], row[1]
            note = row[2] if len(row) > 2 else ""
            tiles += (f'<div class="viz-tile"><div class="viz-tile-label">{html.escape(label)}</div>'
                      f'<div class="viz-tile-value">{html.escape(value)}</div>'
                      f'<div class="viz-tile-note">{html.escape(note)}</div></div>')
        return [nodes.raw("", f'<div class="viz viz-tiles">{tiles}</div>', format="html")]


class BarChart(Directive):
    """label | value. One series; :emphasis: names the 1-based row drawn in the accent, the rest in gray."""
    has_content = True
    optional_arguments = 1
    final_argument_whitespace = True
    option_spec = {"unit": directives.unchanged, "subtitle": directives.unchanged,
                   "emphasis": directives.positive_int}

    def run(self):
        rows = _rows(self.content)
        unit = self.options.get("unit", "")
        emphasis = self.options.get("emphasis")
        top = max(_number(row[1]) for row in rows)
        body = '<div class="viz-bars">'
        for index, (label, value) in enumerate((row[0], row[1]) for row in rows):
            muted = emphasis is not None and index + 1 != emphasis
            width = 100 * _number(value) / top if top else 0
            shown = f"{value} {unit}".strip()
            body += (f'<div class="viz-bar-label">{html.escape(label)}</div>'
                     f'<div class="viz-bar-track" tabindex="0" data-tip-value="{html.escape(shown)}" '
                     f'data-tip-label="{html.escape(label)}">'
                     f'<div class="viz-bar{" viz-bar-muted" if muted else ""}" style="width:{width:.2f}%"></div>'
                     f'<span class="viz-bar-value">{html.escape(shown)}</span></div>')
        body += "</div>"
        table = _table(["", unit or "Value"], [[row[0], row[1]] for row in rows])
        return [_figure(self.arguments[0] if self.arguments else "", self.options.get("subtitle"), body, table,
                        "barchart")]


class MeterList(Directive):
    """label | part | whole | note. Each row is one ratio against its own whole."""
    has_content = True
    optional_arguments = 1
    final_argument_whitespace = True
    option_spec = {"unit": directives.unchanged, "subtitle": directives.unchanged}

    def run(self):
        rows = _rows(self.content)
        unit = self.options.get("unit", "")
        body = '<div class="viz-meters">'
        table_rows = []
        for row in rows:
            label, part, whole = row[0], row[1], row[2]
            note = row[3] if len(row) > 3 else ""
            share = 100 * _number(part) / _number(whole)
            figure = f"{part} of {whole} {unit}".strip()
            percent = f"{share:.0f}%" if share >= 10 else f"{share:.1f}%"
            body += (f'<div class="viz-meter-row" tabindex="0" data-tip-value="{html.escape(figure)} ({percent})" '
                     f'data-tip-label="{html.escape(label)}">'
                     f'<div class="viz-meter-name">{html.escape(label)}'
                     f'<span class="viz-meter-note">{html.escape(note)}</span></div>'
                     f'<div class="viz-meter-track"><div class="viz-meter-fill" style="width:{share:.2f}%"></div></div>'
                     f'<div class="viz-meter-figure"><strong>{percent}</strong> {html.escape(figure)}</div></div>')
            table_rows.append([label, f"{part} {unit}".strip(), f"{whole} {unit}".strip(), percent])
        body += "</div>"
        table = _table(["", "Part", "Whole", "Share"], table_rows)
        return [_figure(self.arguments[0] if self.arguments else "", self.options.get("subtitle"), body, table,
                        "meterlist")]


class Mermaid(Directive):
    """A Mermaid diagram, rendered in the browser by the bundled mermaid.min.js."""
    has_content = True
    optional_arguments = 1
    final_argument_whitespace = True

    def run(self):
        source = html.escape("\n".join(self.content))
        caption = f"<figcaption>{html.escape(self.arguments[0])}</figcaption>" if self.arguments else ""
        return [nodes.raw("", f'<figure class="diagram"><pre class="mermaid" data-source="{source}">{source}</pre>'
                              f"{caption}</figure>", format="html")]


def setup(app):
    app.add_directive("stat-tiles", StatTiles)
    app.add_directive("bar-chart", BarChart)
    app.add_directive("meter-list", MeterList)
    app.add_directive("mermaid", Mermaid)
    return {"parallel_read_safe": True, "parallel_write_safe": True}
