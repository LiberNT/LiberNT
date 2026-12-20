/*
 * PROJECT:     LiberNT HTML document
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A method the object does not have is error 438, a value that is no function 5002, a member of undefined 5007 (jscript api.js, E_NO_PROPERTY, E_NOT_FUNC, E_OBJECT_EXPECTED)
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
function run_tests() {
    function check(name, expected, f) {
        var number = null;

        try {
            f();
        } catch (e) {
            number = e.number & 0xffff;
        }
        ok(number === expected, name + ": error " + number);
    }
    var undef, o = { value: 1 };

    check("missing method", 438, function () { o.missing(); });
    check("missing method of an array", 438, function () { [1, 2, 3].test(); });
    check("missing method of the document", 438, function () { document.noSuchMethod(); });
    check("number called", 5002, function () { o.value(); });
    check("member of undefined", 5007, function () { undef.x(); });
    check("member of null set", 5007, function () { o = null; o.x = 1; });
}
