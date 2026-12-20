/*
 * PROJECT:     LiberNT HTML document
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     JS gate pin of document.namespaces as measured on Windows 11 on 2026-12-14: in the mode 9 one collection
 *              on MSNamespaceInfoCollection.prototype whose members are length, add and item; add answers an
 *              MSNamespaceInfo and adds it, item answers by index or by name or throws Invalid argument, and the
 *              collection is called like its item; in the modes 10 and 11 there is no namespaces on a document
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
    var own = function (o, k) { return Object.prototype.hasOwnProperty.call(o, k); };
    var tag = function (o) { return o === null ? "null" : o === undefined ? "undefined" : Object.prototype.toString.call(o); };
    var ns, proto, info, again, anon, k, list = "", n;
    if (document.documentMode >= 10) {
        ok(typeof document.namespaces === "undefined", "in the mode " + document.documentMode + " a document has no namespaces: " + typeof document.namespaces);
        ok(!own(Document.prototype, "namespaces"), "and Document.prototype does not own the member");
        n = false;
        try { document.namespaces.length; } catch (e) { n = true; }
        ok(n, "reading the length of it throws");
        return;
    }
    ns = document.namespaces;
    proto = MSNamespaceInfoCollection.prototype;
    ok(ns === document.namespaces, "one collection for a document");
    ok(Object.getPrototypeOf(ns) === proto && Object.getPrototypeOf(proto) === Object.prototype, "on MSNamespaceInfoCollection.prototype, which is on Object.prototype");
    ok(tag(ns) === "[object MSNamespaceInfoCollection]" && proto.constructor === MSNamespaceInfoCollection && tag(proto.constructor) === "[object MSNamespaceInfoCollection]",
       "it reads [object MSNamespaceInfoCollection], and so does its constructor: " + tag(ns) + " " + tag(proto.constructor));
    for (k in ns)
        list += (list ? "," : "") + k;
    ok(list === "length,add,item", "for-in of the collection lists length, add and item, in that order: " + list);
    ok(ns.length === 0, "of the length 0: " + ns.length);
    info = ns.add("lnt", "urn:lnt");
    ok(info !== null && typeof info === "object" && tag(info) === "[object MSNamespaceInfo]", "add answers an MSNamespaceInfo: " + tag(info));
    ok(info.name === "lnt" && info.urn === "urn:lnt" && info.readyState === "complete", "with the name, the urn and the readyState complete: " + info.name + " " + info.urn + " " + info.readyState);
    ok(ns.length === 1, "and the length becomes 1: " + ns.length);
    ok(ns.item(0) === info && ns.item("lnt") === info, "item answers it by index and by name");
    ok(ns(0) === info && ns("lnt") === info, "and the collection called like its item");
    n = 0;
    try { ns.item(5); } catch (e) { n = e.number >>> 0; }
    ok(n === 0x80070057, "item(5) throws Invalid argument: " + n);
    again = ns.add("lnt", "urn:again");
    ok(again !== info && again.name === "lnt" && ns.length === 2 && ns.item(1) === again, "the same name can be added again: " + ns.length);
    anon = ns.add();
    ok(anon !== null && typeof anon === "object" && tag(anon) === "[object MSNamespaceInfo]" && ns.length === 3 && ns.item(2) === anon, "add without an argument answers an object too, and adds it: " + ns.length);
    ok(ns.toString() === "[object MSNamespaceInfoCollection]", "by its own toString: " + ns.toString());
}
