/*
 * PROJECT:     LiberNT HTML document
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     JS gate pin of two objects of the mode 9 as Wine's documentmode reads them: the namespaces of a
 *              document are an MSNamespaceInfoCollection and an event object of createEventObject is an MSEventObj,
 *              by their own toString and by Object.prototype.toString alike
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
    var n = document.namespaces, e, r;
    ok(n.toString() === "[object MSNamespaceInfoCollection]", "the toString of the namespaces: " + n);
    ok(Object.prototype.toString.call(n) === "[object MSNamespaceInfoCollection]", "the tag of the namespaces: " + Object.prototype.toString.call(n));
    ok(!Array.isArray(n) && n.length === 0, "the namespaces are an empty collection, not an array");
    e = document.createEventObject();
    ok(e.toString() === "[object MSEventObj]", "the toString of an event object: " + e);
    ok(Object.prototype.toString.call(e) === "[object MSEventObj]", "the tag of an event object: " + Object.prototype.toString.call(e));
    ok(e.type === "", "the type of the event object is \"\": " + JSON.stringify(e.type));
    ok(e.srcElement === null, "the srcElement of the event object is null: " + String(e.srcElement));
}
