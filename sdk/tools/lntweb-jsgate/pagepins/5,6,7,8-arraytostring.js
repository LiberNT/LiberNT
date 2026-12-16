/*
 * PROJECT:     LiberNT HTML document
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     JS gate pin of Array.prototype.toString on a host node below document mode 9 (Wine's
 *              documentmode builtin_obj): it throws "Array object expected" (0x800a13a7) for the body,
 *              an array of the script is printed as before and the body still prints "[object]", in
 *              document modes 5, 6, 7 and 8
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
        Array.prototype.toString.call(document.body);
    } catch (ex) {
        e = ex.number;
    }
    ok(e === 0xa13a7 - 0x80000000, "Array.prototype.toString on the body threw " + e);
    ok(Array.prototype.toString.call([1, 2]) === "1,2", "Array.prototype.toString on [1, 2] returned " + Array.prototype.toString.call([1, 2]));
    ok(String(document.body) === "[object]", "the body prints " + String(document.body));
}
