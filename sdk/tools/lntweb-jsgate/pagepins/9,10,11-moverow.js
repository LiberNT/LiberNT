/*
 * PROJECT:     LiberNT HTML document
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     JS gate pin of moveRow of a table and of its section as measured on Windows 11 on 2026-12-13: the
 *              moved row is answered, -1 is the last row, an index out of range throws and changes nothing
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
function run_tests() {
    try {
        checks();
    } catch (e) {
        ok(false, "exception: " + e);
    }
}

function own(object, name) {
    return Object.prototype.hasOwnProperty.call(object, name);
}

function checks() {
    var t = document.createElement("table"), s, r, thrown;
    function ids() { var out = [], rows = t.rows, i; for (i = 0; i < rows.length; i++) out.push(rows[i].id); return out.join(","); }
    t.innerHTML = "<tbody><tr id=\"a\"><td>1</td></tr><tr id=\"b\"><td>2</td></tr><tr id=\"c\"><td>3</td></tr></tbody>";
    s = t.rows[0].parentNode;
    ok(own(HTMLTableElement.prototype, "moveRow") && own(HTMLTableSectionElement.prototype, "moveRow"),
       "moveRow is a member of the table and table section prototypes");
    r = t.moveRow(0, 1);
    ok(r === t.rows[1] && ids() === "b,a,c", "moveRow(0, 1) swaps the first two rows and answers the moved row: " + ids());
    r = t.moveRow(-1, 0);
    ok(r && r.id === "c" && ids() === "c,b,a", "-1 is the last row: " + ids());
    r = t.moveRow(2, -1);
    ok(r && r.id === "a" && ids() === "c,b,a", "-1 is the last place: " + ids());
    r = s.moveRow(0, 2);
    ok(r && r.id === "c" && ids() === "b,a,c", "the section moves its rows too: " + ids());
    thrown = "";
    try {
        t.moveRow(3, 0);
    } catch (e) {
        thrown = String(e.number);
    }
    ok(thrown === String(0x80070057 | 0) && ids() === "b,a,c", "a source out of range throws 0x80070057 and changes nothing: " + thrown + " " + ids());
    thrown = "";
    try {
        t.moveRow(0, 5);
    } catch (e) {
        thrown = String(e.number);
    }
    ok(thrown === String(0x80070057 | 0) && ids() === "b,a,c", "a target out of range throws 0x80070057 and changes nothing: " + thrown + " " + ids());
    thrown = "";
    try {
        t.moveRow(-2, 0);
    } catch (e) {
        thrown = String(e.number);
    }
    ok(thrown === String(0x80070057 | 0) && ids() === "b,a,c", "-2 is out of range: " + thrown + " " + ids());
}
