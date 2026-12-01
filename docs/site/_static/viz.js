// SPDX-License-Identifier: Apache-2.0
// Tooltips for the charts, and Mermaid rendering that follows the theme toggle.
(function () {
  "use strict";

  // One tooltip for every chart: the value leads, the label follows. Hover and keyboard focus show the same.
  var tip = null;
  function show(target, x, y) {
    if (!tip) {
      tip = document.createElement("div");
      tip.className = "viz-tip";
      tip.setAttribute("role", "tooltip");
      tip.appendChild(document.createElement("strong"));
      tip.appendChild(document.createElement("span"));
      document.body.appendChild(tip);
    }
    tip.firstChild.textContent = target.dataset.tipValue;
    tip.lastChild.textContent = target.dataset.tipLabel;
    tip.hidden = false;
    var box = tip.getBoundingClientRect();
    tip.style.left = Math.max(8, Math.min(x + 14, window.innerWidth - box.width - 8)) + "px";
    tip.style.top = Math.max(8, y - box.height - 12) + "px";
  }
  function hide() {
    if (tip) { tip.hidden = true; }
  }
  document.addEventListener("pointermove", function (event) {
    var target = event.target.closest ? event.target.closest("[data-tip-value]") : null;
    if (target) { show(target, event.clientX, event.clientY); } else { hide(); }
  });
  document.addEventListener("focusin", function (event) {
    var target = event.target.closest ? event.target.closest("[data-tip-value]") : null;
    if (target) {
      var box = target.getBoundingClientRect();
      show(target, box.left + box.width / 2, box.top);
    }
  });
  document.addEventListener("focusout", hide);

  // Mermaid draws once with fixed colours, so the diagrams are drawn again when the theme changes.
  function isDark() {
    var theme = document.body.dataset.theme;
    if (theme === "dark") { return true; }
    if (theme === "light") { return false; }
    return window.matchMedia("(prefers-color-scheme: dark)").matches;
  }
  function drawDiagrams() {
    if (!window.mermaid) { return; }
    var dark = isDark();
    var nodes = document.querySelectorAll("pre.mermaid");
    nodes.forEach(function (node) {
      node.removeAttribute("data-processed");
      node.textContent = node.dataset.source;
    });
    window.mermaid.initialize({
      startOnLoad: false,
      securityLevel: "strict",
      theme: "base",
      fontFamily: 'system-ui, -apple-system, "Segoe UI", sans-serif',
      themeVariables: dark
        ? { darkMode: true, background: "#131416", primaryColor: "#14304f", primaryTextColor: "#f0efec",
            primaryBorderColor: "#3987e5", lineColor: "#c3c2b7", secondaryColor: "#2c2c2a",
            tertiaryColor: "#1a1a19", noteBkgColor: "#2c2c2a", noteTextColor: "#f0efec",
            noteBorderColor: "#52514e", actorLineColor: "#52514e", signalColor: "#c3c2b7",
            signalTextColor: "#f0efec", clusterBkg: "#1a1a19", clusterBorder: "#52514e",
            edgeLabelBackground: "#131416" }
        : { background: "#ffffff", primaryColor: "#e6f0fc", primaryTextColor: "#0b0b0b",
            primaryBorderColor: "#2a78d6", lineColor: "#52514e", secondaryColor: "#f0efec",
            tertiaryColor: "#fcfcfb", noteBkgColor: "#f0efec", noteTextColor: "#0b0b0b",
            noteBorderColor: "#c3c2b7", actorLineColor: "#c3c2b7", signalColor: "#52514e",
            signalTextColor: "#0b0b0b", clusterBkg: "#fcfcfb", clusterBorder: "#c3c2b7",
            edgeLabelBackground: "#ffffff" }
    });
    window.mermaid.run({ nodes: nodes });
  }
  document.addEventListener("DOMContentLoaded", function () {
    drawDiagrams();
    new MutationObserver(drawDiagrams).observe(document.body, { attributes: true, attributeFilter: ["data-theme"] });
    window.matchMedia("(prefers-color-scheme: dark)").addEventListener("change", drawDiagrams);
  });
})();
