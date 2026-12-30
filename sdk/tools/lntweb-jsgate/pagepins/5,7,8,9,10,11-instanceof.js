/*
 * PROJECT:     LiberNT HTML document
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     JS gate pin of instanceof with null on the right (Wine's documentmode nullDisp): it throws
 *              "Function expected" (0x800a138a) in every document mode, and instanceof with a constructor
 *              is not changed, in document modes 5, 7, 8, 9, 10 and 11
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
    var e = 0;
    try {
        (new Object()) instanceof null;
    } catch (ex) {
        e = ex.number;
    }
    ok(e === 0xa138a - 0x80000000, "instanceof null threw " + e + " in document mode " + document.documentMode);
    ok(({}) instanceof Object && new Date() instanceof Date && !(new Date() instanceof Array), "instanceof with a constructor is not changed");
}
