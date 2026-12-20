/*
 * PROJECT:     LiberNT HTML document
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     JS gate pin of XMLHttpRequest.create as Wine's documentmode reads it from the mode 9 on: a function
 *              without an own toString that still answers the native text, which makes an XMLHttpRequest with or
 *              without new.target being set, and which fails with 0x8000ffff under new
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
    var c = XMLHttpRequest.create, names, num = "", r;
    names = Object.getOwnPropertyNames(c).join(",");
    ok(typeof c === "function", "XMLHttpRequest.create is a function");
    ok(names.indexOf("toString") < 0, "toString is not an own member of XMLHttpRequest.create: " + names);
    r = c.toString();
    ok(r === "\nfunction create() {\n    [native code]\n}\n", "the toString of XMLHttpRequest.create: " + JSON.stringify(r));
    ok(c() instanceof XMLHttpRequest, "XMLHttpRequest.create() makes an XMLHttpRequest");
    ok(c.call(Object) instanceof XMLHttpRequest, "XMLHttpRequest.create with Object as this makes an XMLHttpRequest");
    try {
        new c();
    } catch (e) {
        num = String(e.number);
    }
    ok(num === String(0x0ffff - 0x80000000), "new XMLHttpRequest.create() fails with 0x8000ffff: " + num);
}
