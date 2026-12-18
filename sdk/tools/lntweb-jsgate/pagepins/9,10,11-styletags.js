/*
 * PROJECT:     LiberNT HTML document
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     JS gate pin of the tags of the three style objects as Wine's documentmode reads them from the mode 9
 *              on: a style is MSStyleCSSProperties, a currentStyle is MSCurrentStyleCSSProperties and a computed
 *              style is CSSStyleDeclaration, by their own toString and by Object.prototype.toString alike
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
    var e = document.createElement("div"), s, c, w, r;
    document.body.appendChild(e);
    s = document.body.style;
    ok(s.toString() === "[object MSStyleCSSProperties]", "the toString of a style: " + s.toString());
    ok(Object.prototype.toString.call(s) === "[object MSStyleCSSProperties]", "the tag of a style: " + Object.prototype.toString.call(s));
    c = e.currentStyle;
    ok(c.toString() === "[object MSCurrentStyleCSSProperties]" && Object.prototype.toString.call(c) === "[object MSCurrentStyleCSSProperties]",
       "the tag of a currentStyle: " + c.toString() + " " + Object.prototype.toString.call(c));
    w = window.getComputedStyle(e);
    ok(w.toString() === "[object CSSStyleDeclaration]" && Object.prototype.toString.call(w) === "[object CSSStyleDeclaration]",
       "the tag of a computed style: " + w.toString() + " " + Object.prototype.toString.call(w));
    e.style.setProperty("color", "red");
    r = [e.style.getPropertyValue("color"), w.getPropertyValue("color")].join("|");
    ok(r === "red|rgb(255, 0, 0)", "a style and its computed style still answer their members: " + r);
}
