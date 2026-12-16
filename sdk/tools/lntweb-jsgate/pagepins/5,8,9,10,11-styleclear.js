/*
 * PROJECT:     LiberNT HTML document
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The clear property of a style reads and writes like the others (style.c IHTMLStyle_put_clear)
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
function run_tests() {
    var e = document.createElement("div"), s = e.style;

    ok(s.clear === "", "clear = " + typeof s.clear);
    s.clear = "both";
    ok(s.clear === "both", "clear after both = " + s.clear);
    ok(/clear:\s*both/i.test(s.cssText), "cssText = " + s.cssText);
    s.clear = "";
    ok(s.clear === "", "clear after the empty string = " + s.clear);
    s.cssText = "clear: left";
    ok(s.clear === "left", "clear from cssText = " + s.clear);
    if (document.documentMode >= 9) {
        ok(s.getPropertyValue("clear") === "left", "getPropertyValue = " + s.getPropertyValue("clear"));
        s.setProperty("clear", "right");
        ok(s.clear === "right", "clear after setProperty = " + s.clear);
        ok(s.removeProperty("clear") === "right" && s.clear === "", "clear after removeProperty = " + s.clear);
        ok(typeof Object.getOwnPropertyDescriptor(CSSStyleDeclaration.prototype, "clear").get === "function", "clear is no accessor");
    }
}
