/*
 * PROJECT:     LiberNT HTML document
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     JS gate pin: in the mode 9 document.namespaces leads to MSNamespaceInfoCollection.prototype, which
 *              leads to Object.prototype (Wine's documentmode prototypes), and keeps its name and its length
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
    var ns = document.namespaces, ctor = typeof MSNamespaceInfoCollection !== "undefined" ? MSNamespaceInfoCollection : null;
    var proto = ctor ? ctor.prototype : null, parent = proto ? Object.getPrototypeOf(proto) : null, r;
    ok(document.documentMode === 9, "the page is in the mode 9: " + document.documentMode);
    ok(proto !== null && Object.getPrototypeOf(ns) === proto,
       "the namespaces collection leads to MSNamespaceInfoCollection.prototype: " + Object.prototype.toString.call(Object.getPrototypeOf(ns)));
    ok(parent === Object.prototype, "which leads to Object.prototype: " + Object.prototype.toString.call(parent));
    ok(Object.prototype.toString.call(ns) === "[object MSNamespaceInfoCollection]", "it reads its name: " + Object.prototype.toString.call(ns));
    ok(ns.toString() === "[object MSNamespaceInfoCollection]", "and by its own toString: " + ns.toString());
    r = ns.length;
    ok(r === 0, "of the length 0: " + r);
}
