/*
 * PROJECT:     LiberNT HTML document
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     JS gate pin of Object.prototype.valueOf called on null (Wine's documentmode nullDisp): below
 *              document mode 10 it hands null back, from mode 10 on it throws "Object expected" (0x800a138f),
 *              and on an object it is not changed, in document modes 5, 7, 8, 9, 10 and 11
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
    var v = document.documentMode, e, r;
    if (v < 10) {
        r = Object.prototype.valueOf.call(null);
        ok(r === null, "valueOf on null gave " + r + " in document mode " + v);
    } else {
        e = 0;
        try {
            Object.prototype.valueOf.call(null);
        } catch (ex) {
            e = ex.number;
        }
        ok(e === 0xa138f - 0x80000000, "valueOf on null threw " + e + " in document mode " + v);
    }
    ok(Object.prototype.valueOf.call({ a: 1 }).a === 1, "valueOf on an object is not changed");
}
