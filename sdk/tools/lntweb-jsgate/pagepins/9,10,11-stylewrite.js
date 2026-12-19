/*
 * PROJECT:     LiberNT HTML document
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     JS gate pin: from the mode 9 on a property of a style that a page's script sets (style.width = "5px")
 *              is written into the style attribute and the text of the style, and asks for a drawing; a member that
 *              is no property of the style stays the page's own
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
function run_tests() {
    try {
        checks();
    } catch (e) {
        ok(false, "exception: " + e);
    }
}

function text(s) {
    return String(s).replace(/\s/g, "");
}

function checks() {
    var el = document.createElement("div"), s = el.style, r;
    s.width = "5px";
    r = text(el.getAttribute("style"));
    ok(r === "width:5px", "style.width = 5px is written into the style attribute: " + r);
    ok(text(s.cssText) === "width:5px", "and into the text of the style: " + s.cssText);
    s.height = "7px";
    r = text(el.getAttribute("style"));
    ok(r === "width:5px;height:7px", "style.height = 7px too: " + r);
    ok(s.width === "5px" && el.style.width === "5px", "width reads back: " + s.width);
    s.foobar = "white";
    r = text(el.getAttribute("style"));
    ok(r === "width:5px;height:7px" && s.foobar === "white", "a member that is no property of the style stays the page's own: " + r + " / " + s.foobar);
    ok(s.removeAttribute("foobar") === false, "removeAttribute(foobar) answers false");
    ok(s.removeAttribute("width") === true, "removeAttribute(width) answers true");
    r = text(el.getAttribute("style"));
    ok(r === "height:7px", "and takes the property off: " + r);
    document.body.appendChild(el);
    __lntRenderCheck();
    s.color = "red";
    ok(__lntRenderCheck() === true, "a property of the style set by a script asks for a drawing");
}
