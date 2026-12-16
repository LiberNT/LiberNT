/*
 * PROJECT:     LiberNT HTML document
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     JS gate pin of the chain of a td as Wine's documentmode reads it in the mode 11: a td leads to the
 *              prototype of a HTMLTableDataCellElement, which leads to the one of a HTMLTableCellElement, which leads
 *              to the one of a HTMLElement, and the cell still answers its members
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
    var td = document.createElement("td"), r;
    ok(HTMLTableDataCellElement.prototype.isPrototypeOf(td) && td instanceof HTMLTableDataCellElement,
       "a td has the prototype of a HTMLTableDataCellElement in its chain: " + Object.prototype.toString.call(Object.getPrototypeOf(td)));
    ok(Object.getPrototypeOf(HTMLTableDataCellElement.prototype) === HTMLTableCellElement.prototype,
       "the prototype of a HTMLTableDataCellElement leads to the one of a HTMLTableCellElement: " + Object.prototype.toString.call(Object.getPrototypeOf(HTMLTableDataCellElement.prototype)));
    ok(Object.getPrototypeOf(HTMLTableCellElement.prototype) === HTMLElement.prototype
       && Object.getPrototypeOf(HTMLElement.prototype) === Element.prototype, "a table cell and an element lead on as before");
    td.colSpan = "3";
    r = [td.colSpan, td.cellIndex, typeof td.getAttribute, td.tagName].join("|");
    ok(r === "3|-1|function|TD", "the cell still answers its members: " + r);
    ok(td instanceof HTMLTableCellElement && td instanceof HTMLElement, "a td is a table cell and an element");
}
