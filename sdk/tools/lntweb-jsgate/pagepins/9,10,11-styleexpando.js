/*
 * PROJECT:     LiberNT HTML document
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     JS gate pin of the style attribute as Wine's documentmode reads it from the mode 9 on: a member
 *              of a style object that is no property of the style is the page's own; removeAttribute leaves it
 *              and answers false, a property of the style goes and answers true
 * COPYRIGHT:   Copyright 2016 Jacek Caban for CodeWeavers (the checks taken from Wine's mshtml tests)
 *              Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
function run_tests() {
    try {
        checks();
    } catch (e) {
        ok(false, "exception: " + e);
    }
}

function checks() {
    var s = document.createElement("div").style, r;
    s.setAttribute("background-color", "black");
    s.foobar = "white";
    r = s.getAttribute("background-color");
    ok(r === "black", "background-color = " + r);
    r = s.foobar;
    ok(r === "white", "foobar prop = " + r);
    r = s.removeAttribute("background-color");
    ok(r === true, "removeAttribute(background-color) returned " + r);
    r = s.removeAttribute("border");
    ok(r === false, "removeAttribute(border) returned " + r);
    r = s.removeAttribute("foobar");
    ok(r === false, "removeAttribute(foobar) returned " + r);
    r = s.removeAttribute("barfoo");
    ok(r === false, "removeAttribute(barfoo) returned " + r);
    r = s.getAttribute("background-color");
    ok(r === "", "background-color after remove = " + r);
    r = s.foobar;
    ok(r === "white", "foobar prop after remove = " + r);
    s.foobar = "red";
    ok(s.foobar === "red" && s.cssText.indexOf("foobar") < 0, "a member of the page is not in the text of the style: " + s.cssText);
}
