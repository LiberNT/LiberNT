/*
 * PROJECT:     LiberNT HTML document
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     JS gate pin: a handler set as an attribute is a function from the mode 9 on and runs on click (in
 *              the mode 11 too); a string assigned to the property answers null and runs nothing; after a setAttribute
 *              and a removeAttribute the handler set before the attribute comes back, and null when nothing was set
 * COPYRIGHT:   Copyright 2016 Jacek Caban for CodeWeavers (the checks taken from Wine's mshtml tests)
 *              Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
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
    var elem, before = function () { rec += "before"; };
    document.body.innerHTML = "<div></div>";
    elem = document.body.firstChild;
    ok(elem.onclick === null, "a fresh element answers null for onclick: " + elem.onclick);
    elem.setAttribute("onclick", "rec += 'attr';");
    ok(typeof elem.onclick === "function", "after setAttribute onclick is a function: " + typeof elem.onclick);
    rec = "";
    elem.click();
    ok(rec === "attr", "the code of the attribute runs on click: " + rec);
    elem.setAttribute("onclick", "rec += 'attr2';");
    rec = "";
    elem.click();
    ok(rec === "attr2", "a second attribute takes the first one's place: " + rec);
    elem.onclick = "rec += 'prop';";
    ok(elem.onclick === null, "a string assigned to onclick answers null: " + elem.onclick);
    rec = "";
    elem.click();
    ok(rec === "", "and runs nothing: " + rec);
    elem.setAttribute("onclick", "rec += 'one';");
    elem.removeAttribute("onclick");
    ok(elem.onclick === null, "after a setAttribute and a removeAttribute onclick is null when nothing was set before: " + elem.onclick);
    rec = "";
    elem.click();
    ok(rec === "", "and nothing runs: " + rec);
    elem.onclick = before;
    elem.setAttribute("onclick", "rec += 'two';");
    ok(typeof elem.onclick === "function" && elem.onclick !== before, "the handler of the attribute takes the place of the function set before: " + (elem.onclick === before));
    rec = "";
    elem.click();
    ok(rec === "two", "and runs: " + rec);
    elem.removeAttribute("onclick");
    ok(elem.onclick === before, "the function set before the attribute comes back after removeAttribute: " + elem.onclick);
    rec = "";
    elem.click();
    ok(rec === "before", "and runs again: " + rec);
    elem.onclick = "rec += 'prop';";
    elem.setAttribute("onclick", "rec += 'three';");
    elem.onclick = "rec += 'prop';";
    elem.removeAttribute("onclick");
    ok(elem.onclick === null, "a handler that a property cleared stays null after removeAttribute: " + elem.onclick);
    rec = "";
    elem.click();
    ok(rec === "", "and nothing runs then: " + rec);
}
