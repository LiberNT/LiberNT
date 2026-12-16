/*
 * PROJECT:     LiberNT HTML document
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     JS gate pin of the argument array of Function.prototype.apply below document mode 9 (Wine's
 *              documentmode builtin_obj): it takes an array, an arguments object and a host object that has
 *              a length, and throws "Array or arguments object expected" (0x800a13a4) for any other
 *              object of the script, in document modes 5, 6, 7 and 8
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
    function pair(a, b) { return a + "|" + b; }
    function number(fn, args) {
        try {
            fn.apply(null, args);
            return 0;
        } catch (ex) {
            return ex.number;
        }
    }
    var elem = document.createElement("div"), plain = new Object();
    elem[0] = "a";
    elem[1] = "b";
    plain[0] = "c";
    plain[1] = "d";

    ok(number(pair, elem) === 0xa13a4 - 0x80000000, "an element without a length threw " + number(pair, elem));
    ok(number(pair, plain) === 0xa13a4 - 0x80000000, "an object without a length threw " + number(pair, plain));
    plain.length = 2;
    ok(number(pair, plain) === 0xa13a4 - 0x80000000, "an object with a length threw " + number(pair, plain));
    elem.length = 2;
    ok(pair.apply(null, elem) === "a|b", "an element with a length gave " + pair.apply(null, elem));
    ok(pair.apply(null, ["g", "h"]) === "g|h", "an array gave " + pair.apply(null, ["g", "h"]));
    ok((function () { return pair.apply(null, arguments); })("e", "f") === "e|f", "an arguments object gave " + (function () { return pair.apply(null, arguments); })("e", "f"));
    ok((function (a) { return a === document.body; }).apply(null, document.getElementsByTagName("body")), "a collection of the page gave its element");
    ok(pair.apply(null, []) === "undefined|undefined" && pair.apply(null, undefined) === "undefined|undefined", "an empty array and no array give no arguments");
}
