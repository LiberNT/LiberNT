/*
 * PROJECT:     LiberNT HTML document
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     JS gate pin of a handler attribute that arrives after the load, as measured on Windows 11 on 2026-12-14:
 *              set with innerHTML, with insertAdjacentHTML or by createElement with setAttribute, onclick is a function,
 *              the attribute gives the text and click() runs the code once; removeAttribute takes it off
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
var rec = "";

function run_tests() {
    try {
        checks();
    } catch (e) {
        ok(false, "exception: " + e);
    }
}

function checks() {
    var host = document.createElement("div"), a, b, c, made, d, r;
    document.body.appendChild(host);
    host.innerHTML = "<div id='a' onclick=\"rec += 'inner';\"><span id='b'></span></div>";
    a = document.getElementById("a");
    b = document.getElementById("b");
    ok(a !== null && typeof a.onclick === "function", "after innerHTML onclick is a function: " + (a ? typeof a.onclick : "no element"));
    ok(a !== null && a.getAttribute("onclick") === "rec += 'inner';", "and the attribute gives its text: " + (a ? a.getAttribute("onclick") : ""));
    rec = "";
    a.click();
    ok(rec === "inner", "click() runs it once: " + rec);
    rec = "";
    b.click();
    ok(rec === "inner", "and it runs when a child's click bubbles: " + rec);
    host.insertAdjacentHTML("beforeend", "<div id='c' onclick=\"rec += 'adjacent';\"></div>");
    c = document.getElementById("c");
    ok(c !== null && typeof c.onclick === "function", "after insertAdjacentHTML onclick is a function: " + (c ? typeof c.onclick : "no element"));
    rec = "";
    c.click();
    ok(rec === "adjacent", "and click() runs it: " + rec);
    made = document.createElement("div");
    made.setAttribute("onclick", "rec += 'made';");
    ok(typeof made.onclick === "function", "createElement with setAttribute: " + typeof made.onclick);
    host.appendChild(made);
    rec = "";
    made.click();
    ok(rec === "made", "and click() runs it once it is in the document: " + rec);
    a.outerHTML = "<div id='d' onclick=\"rec += 'outer';\"></div>";
    d = document.getElementById("d");
    ok(d !== null && typeof d.onclick === "function", "after outerHTML onclick is a function: " + (d ? typeof d.onclick : "no element"));
    rec = "";
    d.click();
    ok(rec === "outer", "and click() runs it: " + rec);
    d.removeAttribute("onclick");
    rec = "";
    d.click();
    ok(rec === "", "removeAttribute takes the handler off: " + rec);
}
