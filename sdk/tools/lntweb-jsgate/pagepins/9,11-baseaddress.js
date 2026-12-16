/*
 * PROJECT:     LiberNT HTML document
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The addresses of links, pictures and quotes are relative to the base element
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
function run_tests() {
    var base = document.createElement("base"), el;

    base.setAttribute("href", "http://other.example.org/dir/page.html");
    document.head.appendChild(base);
    el = document.createElement("a");
    el.setAttribute("href", "sub/x.html");
    ok(el.href === "http://other.example.org/dir/sub/x.html", "a.href = " + el.href);
    ok(el.hostname === "other.example.org", "a.hostname = " + el.hostname);
    el = document.createElement("img");
    el.setAttribute("src", "p.png");
    ok(el.src === "http://other.example.org/dir/p.png", "img.src = " + el.src);
    el = document.createElement("q");
    el.setAttribute("cite", "c.html");
    ok(el.cite === "http://other.example.org/dir/c.html", "q.cite = " + el.cite);
    document.head.removeChild(base);
    el = document.createElement("a");
    el.setAttribute("href", "http://winetest.example.org/y.html");
    ok(el.href === "http://winetest.example.org/y.html", "a.href without a base = " + el.href);
}
