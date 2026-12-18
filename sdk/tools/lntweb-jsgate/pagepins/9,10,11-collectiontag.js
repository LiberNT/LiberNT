/*
 * PROJECT:     LiberNT HTML document
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     JS gate pin of an element collection as Wine's documentmode reads it from the mode 9 on: what
 *              getElementsByTagName answers is an HTMLCollection by its own toString and by Object.prototype.toString
 *              alike, and still answers its members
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
    var e = document.createElement("div"), r, text = "";
    function tag(c) { return c.toString() + " " + Object.prototype.toString.call(c); }
    e.innerHTML = "<p class=\"k\">a</p><p name=\"n\">b</p>";
    document.body.appendChild(e);
    r = document.body.getElementsByTagName("p");
    ok(tag(r) === "[object HTMLCollection] [object HTMLCollection]", "getElementsByTagName of an element: " + tag(r));
    r = document.getElementsByTagName("p");
    ok(tag(r) === "[object HTMLCollection] [object HTMLCollection]", "getElementsByTagName of the document: " + tag(r));
    r = document.body.getElementsByTagName("p");
    ok(r.length === 2 && r[0].tagName === "P" && r[1].textContent === "b" && r.item(0) === r[0], "the collection still answers its members");
}
