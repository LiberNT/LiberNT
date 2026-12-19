/*
 * PROJECT:     LiberNT HTML document
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     JS gate pin of the methods of the language in the old document modes: they are functions there,
 *              as the ECMAScript specification says of every built-in function (a method of the page is a host
 *              object below the mode 9, a method of an array, a string or the language is not)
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
    var v = document.documentMode, array = [1, 2, 3], O = ({}).constructor;
    if (v >= 9)
        return;
    ok(typeof array.push === "function" && typeof array.join === "function" && typeof array.slice === "function", "the methods of an array are functions: " + typeof array.push);
    ok(typeof "a,b".split === "function" && typeof "a,b".indexOf === "function" && typeof "a,b".split(",") === "object" && "a,b".split(",").join("-") === "a-b",
       "the methods of a string are functions: " + typeof "a,b".split);
    ok(typeof O.keys === "function" && typeof ({}).hasOwnProperty === "function" && typeof (function () {}).call === "function", "the methods of Object and of functions are functions");
    ok(array.slice(1).concat([9]).join("-") === "2-3-9" && array.push(4) === 4 && array.join("") === "1234", "an array runs its methods: " + array.join(""));
    ok(array.push === Array.prototype.push && array.join === array.join && "a".split === "a".split, "a method of the language read twice is the same function: " + (array.push === Array.prototype.push));
    ok(typeof Array.prototype.join === "function" && typeof String.prototype.indexOf === "function" && typeof Function.prototype.call === "function" && typeof Number.prototype.toString === "function",
       "the prototypes of the language hold functions: " + typeof Array.prototype.join);
    ok(typeof document.createElement === "object" && typeof document.body.getAttribute === "object" && typeof document.body.getAttribute === "object",
       "a method of the page is a host object, as before: " + typeof document.createElement);
}
