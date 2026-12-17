/*
 * PROJECT:     LiberNT HTML document
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     JS gate pin of the selectors of a comment element in document mode 8 (Wine's documentmode
 *              elem_props, and the Windows 11 measurement qs_IE8.txt): the comment has querySelectorAll and
 *              querySelector as host method objects; they answer an empty collection and null, and an invalid
 *              selector raises "Invalid argument" (0x80070057); a text node has neither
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
    var c = document.createComment("x"), t = document.createTextNode("x"), e, r, d;
    ok(document.documentMode === 8, "the document mode is " + document.documentMode);
    ok("querySelectorAll" in c && "querySelector" in c, "a comment has querySelectorAll and querySelector");
    ok(typeof c.querySelectorAll === "object" && typeof c.querySelector === "object", "they are host method objects: " + typeof c.querySelectorAll);
    ok(c.querySelectorAll === c.querySelectorAll, "querySelectorAll of a comment is the same object on two reads");
    r = c.querySelectorAll("*");
    ok(r.length === 0 && r.item(0) === null, "querySelectorAll('*') of a comment gives " + r.length + " items");
    ok(c.querySelector("*") === null && c.querySelector("div") === null, "querySelector of a comment gives null");
    ok(c.querySelectorAll().length === 0 && c.querySelector() === null, "without an argument: an empty collection and null");
    e = 0;
    try {
        c.querySelectorAll("!");
    } catch (ex) {
        e = ex.number;
    }
    ok(e === -2147024809, "querySelectorAll with an invalid selector threw " + e);
    d = document.createComment("y");
    document.body.appendChild(d);
    ok("querySelectorAll" in d && d.querySelectorAll("*").length === 0 && d.querySelector("div") === null, "a comment in the document has them too");
    ok(!("querySelectorAll" in t) && !("querySelector" in t), "a text node has querySelectorAll or querySelector");
    ok(document.createElement("div").querySelectorAll("*").length === 0, "an element without descendants answers an empty collection");
}
