/*
 * PROJECT:     LiberNT HTML document
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     JS gate pin of the toString of an area as Wine's documentmode reads it from the mode 9 on: on an area
 *              it answers the href, on an element of another kind it fails with 0x8000ffff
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
    var area = document.createElement("area"), a = document.createElement("a"), num = "", r;
    area.href = "http://winetest.example.org/x.html";
    ok(area.toString() === "http://winetest.example.org/x.html", "the toString of an area is its href: " + area);
    ok(area.toString() === HTMLAreaElement.prototype.toString.call(area), "it is the toString of the prototype of an area");
    try {
        HTMLAreaElement.prototype.toString.call(a);
    } catch (e) {
        num = String(e.number);
    }
    ok(num === String(0x8000ffff | 0), "the toString of an area on an anchor fails with 0x8000ffff: " + num);
    r = a.toString();
    ok(r === "", "the toString of an anchor without href is still \"\": " + r);
    a.href = "http://winetest.example.org/y.html";
    ok(a.toString() === "http://winetest.example.org/y.html", "the toString of an anchor is its href: " + a);
}
