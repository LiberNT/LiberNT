/*
 * PROJECT:     LiberNT HTML document
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     JS gate pin of the style sheet of an element as measured on Windows 11 on 2026-12-14: the sheet of a
 *              style element and of a link without a file is an instance of CSSStyleSheet and StyleSheet whose
 *              constructor reads [object CSSStyleSheet]; below the mode 11 the styleSheet is the same object, and so
 *              is the item of document.styleSheets; in the mode 11 there is no styleSheet
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
function run_tests() {
    try {
        checks();
    } catch (e) {
        ok(false, "exception: " + e);
    }
}

function checks() {
    var own = function (o, k) { return Object.prototype.hasOwnProperty.call(o, k); };
    var tag = function (o) { return o === null ? "null" : o === undefined ? "undefined" : Object.prototype.toString.call(o); };
    var style = document.createElement("style"), link = document.createElement("link"), s, l, sheets, r;
    style.textContent = "div { border: none }";
    document.head.appendChild(style);
    link.rel = "stylesheet";
    document.head.appendChild(link);
    s = style.sheet;
    ok(typeof s === "object" && s !== null && tag(s) === "[object CSSStyleSheet]", "the sheet of a style element is an object that answers [object CSSStyleSheet]: " + tag(s));
    ok(s instanceof CSSStyleSheet && s instanceof StyleSheet, "an instance of CSSStyleSheet and of StyleSheet");
    ok(s.constructor === CSSStyleSheet && tag(s.constructor) === "[object CSSStyleSheet]", "its constructor is CSSStyleSheet and reads [object CSSStyleSheet]: " + tag(s.constructor));
    ok(Object.getPrototypeOf(s) === CSSStyleSheet.prototype && Object.getPrototypeOf(CSSStyleSheet.prototype) === StyleSheet.prototype && Object.getPrototypeOf(StyleSheet.prototype) === Object.prototype,
       "its prototype is CSSStyleSheet.prototype, on StyleSheet.prototype, on Object.prototype");
    ok(s.rules !== null && typeof s.rules === "object" && s.rules.length === 1 && s.cssRules !== null && typeof s.cssRules === "object" && s.cssRules.length === 1,
       "rules and cssRules are objects of the length 1: " + (s.rules && s.rules.length) + " " + (s.cssRules && s.cssRules.length));
    l = link.sheet;
    ok(typeof l === "object" && l !== null && tag(l) === "[object CSSStyleSheet]" && l instanceof CSSStyleSheet, "a link without a file has a sheet too: " + tag(l));
    ok(link.sheet === l && style.sheet === s, "the same object each time");
    sheets = document.styleSheets;
    r = sheets.length > 1 ? String(sheets[1] === l) + " " + String(sheets.item(1) === l) : "no second item";
    ok(sheets.length >= 2 && sheets[0] === s && sheets.item(0) === s, "the item of document.styleSheets of the style element is that object: " + (sheets.length > 0 ? String(sheets[0] === s) + " " + String(sheets.item(0) === s) : "empty"));
    ok(sheets.length >= 2 && sheets[1] === l && sheets.item(1) === l, "and the item of the link is its sheet: " + r);
    ok(own(HTMLStyleElement.prototype, "sheet") && own(HTMLLinkElement.prototype, "sheet"), "the prototypes of a style element and of a link own sheet: " + own(HTMLStyleElement.prototype, "sheet") + " " + own(HTMLLinkElement.prototype, "sheet"));
    if (document.documentMode < 11) {
        ok(style.styleSheet === s, "below the mode 11 the styleSheet of a style element is the same object: " + String(style.styleSheet === s));
        ok(link.styleSheet === l, "and the styleSheet of a link: " + String(link.styleSheet === l));
        ok(own(HTMLStyleElement.prototype, "styleSheet") && own(HTMLLinkElement.prototype, "styleSheet"), "and both prototypes own styleSheet");
    } else {
        ok(style.styleSheet === undefined && link.styleSheet === undefined, "in the mode 11 neither has a styleSheet: " + typeof style.styleSheet + " " + typeof link.styleSheet);
        ok(!own(HTMLStyleElement.prototype, "styleSheet") && !own(HTMLLinkElement.prototype, "styleSheet"), "and neither prototype owns the member");
    }
}
