/*
 * PROJECT:     LiberNT HTML document
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     JS gate pin of for-in over a Proxy: a key deleted while enumerating is not visited and a key
 *              the proxy reports only after the visit point is; a plain object is unchanged
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
var oks = 0, fails = 0;
function ok(b, m) { if (b) oks++; else { fails++; print("FAIL: " + m); } }
var keys = ["a", "b", "c", "d"];
var p = new Proxy({}, {
    ownKeys: function () { return keys.slice(); },
    getOwnPropertyDescriptor: function (t, k) { return keys.indexOf(k) >= 0 ? { value: 1, enumerable: true, configurable: true, writable: true } : undefined; },
    has: function (t, k) { return keys.indexOf(k) >= 0; }
});
var seen = [];
for (var k in p) {
    seen.push(k);
    if (k === "b") { keys.splice(keys.indexOf("c"), 1); keys.push("e"); }
}
ok(seen.indexOf("c") < 0, "for-in over Proxy visited deleted key c: " + seen);
ok(seen.indexOf("e") >= 0, "for-in over Proxy skipped key e added during enumeration: " + seen);
ok(seen.join() === "a,b,d,e", "for-in over Proxy order " + seen);
var o = { a: 1, b: 1, c: 1 }, s2 = [];
for (var k2 in o) { s2.push(k2); if (k2 === "a") { delete o.b; o.z = 1; } }
ok(s2.join() === "a,c", "for-in over plain object " + s2);
print("RESULT oks=" + oks + " fails=" + fails);
