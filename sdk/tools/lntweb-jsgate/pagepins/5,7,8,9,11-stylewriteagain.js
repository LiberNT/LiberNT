/*
 * PROJECT:     LiberNT HTML document
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A style property written after the style attribute or cssText changed stays (CSSOM, style attribute and declaration block)
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
function run_tests() {
    var e = document.createElement("div"), s = e.style;

    s.cssText = "color: red";
    ok(/color:\s*red/i.test(s.cssText), "cssText of a new element = " + s.cssText);
    s.color = "blue";
    ok(s.color === "blue", "first write after cssText = " + s.color);
    s.cssText = "color: red";
    s.color = "green";
    ok(s.color === "green", "second write after cssText = " + s.color);
    s.width = "3px";
    ok(s.color === "green" && s.width === "3px", "after another property: " + s.cssText);
    s.cssText = "width: 5px";
    s.color = "";
    s.color = "red";
    ok(s.color === "red" && s.width === "5px", "after cssText without the property: " + s.cssText);
    s.cssText = "overflow: hidden";
    ok(s.color === "" && s.overflow === "hidden", "cssText replaces all: " + s.cssText);
}
