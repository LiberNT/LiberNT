/*
 * PROJECT:     LiberNT HTML document
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     JS gate pin of applyElement of HTMLElement as measured on Windows 11 on 2026-12-13: outside puts the
 *              element inside the given one at its own place, inside puts the given one inside it with its content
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
    var p = document.createElement("div"), x = document.createElement("span"), y = document.createElement("b"), z = document.createElement("i"), r;
    p.innerHTML = "A";
    p.appendChild(x);
    p.appendChild(z);
    ok(Object.prototype.hasOwnProperty.call(HTMLElement.prototype, "applyElement"), "applyElement is a member of HTMLElement.prototype");
    r = x.applyElement(y, "outside");
    ok(r === y && y.parentNode === p && x.parentNode === y && p.innerHTML === "A<b><span></span></b><i></i>",
       "outside puts the element inside y at its own place: " + p.innerHTML);
    x.innerHTML = "t<u>u</u>";
    r = x.applyElement(z, "inside");
    ok(r === z && z.parentNode === x && x.innerHTML === "<i>t<u>u</u></i>", "inside puts y inside the element with its content: " + x.innerHTML);
    ok(p.innerHTML === "A<b><span><i>t<u>u</u></i></span></b>", "the tree around it stays: " + p.innerHTML);
}
