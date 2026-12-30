/*
 * PROJECT:     LiberNT HTML document
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     JS gate pin of createElement without a tag (Windows 11, measured in the modes 5, 7, 8 and 11):
 *              below document mode 9 it gives an element whose tagName is null, also when apply has no argument
 *              array, null or an empty one; undefined, null, the empty string and a number are the tag as they
 *              are; from mode 9 on a missing argument throws "Argument not optional" (0x8000ffff)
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
    var v = document.documentMode, e, m;
    if (v < 9) {
        m = document.createElement;
        ok(document.createElement().tagName === null, "createElement without a tag gives " + document.createElement().tagName);
        ok(document.createElement(undefined).tagName === undefined, "createElement(undefined) gives " + document.createElement(undefined).tagName);
        ok(document.createElement(null).tagName === null, "createElement(null) gives " + document.createElement(null).tagName);
        ok(document.createElement("").tagName === "", "createElement('') gives " + document.createElement("").tagName);
        ok(document.createElement(5).tagName === "5", "createElement(5) gives " + document.createElement(5).tagName);
        ok(m.apply(document).tagName === null && m.apply(document, null).tagName === null && m.apply(document, []).tagName === null && m.call(document).tagName === null,
           "apply without an argument array, with null or with an empty one, and call without a tag give an element whose tagName is null");
    } else {
        e = 0;
        try {
            document.createElement();
        } catch (ex) {
            e = ex.number;
        }
        ok(e === -2147418113, "createElement without an argument threw " + e + " in document mode " + v);
    }
    ok(document.createElement("div").tagName === "DIV" && document.createElement("span").tagName === "SPAN", "a tag is made as before");
}
