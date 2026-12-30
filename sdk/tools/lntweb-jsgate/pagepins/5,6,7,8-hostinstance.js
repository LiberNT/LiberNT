/*
 * PROJECT:     LiberNT HTML document
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     JS gate pin of instanceof below document mode 9 (Wine's documentmode builtin_obj and the
 *              Windows 11 measurement inst_IE5, inst_IE7, inst_IE8): no host object is an instance of
 *              Object, and an object of the script still is, in document modes 5, 6, 7 and 8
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
    ok(document.documentMode < 9, "the document mode is " + document.documentMode);
    ok(!(window instanceof Object), "the window is an instance of Object");
    ok(!(document instanceof Object), "the document is an instance of Object");
    ok(window.self instanceof Object === false, "window.self is an instance of Object");
    ok(document.body instanceof Object === false, "the body is an instance of Object");
    ok(document.createElement("div") instanceof Object === false, "an element of the page is an instance of Object");
    ok(document.createAttribute("x") instanceof Object === false, "an attribute node is an instance of Object");
    ok(document.createTextNode("x") instanceof Object === false, "a text node is an instance of Object");
    ok(document.getElementsByTagName("*") instanceof Object === false, "a collection of the page is an instance of Object");
    ok(navigator instanceof Object === false, "the navigator is an instance of Object");
    ok(location instanceof Object === false, "the location is an instance of Object");
    ok(document.styleSheets instanceof Object === false, "the style sheets are an instance of Object");
    ok(({}) instanceof Object, "an object literal is not an instance of Object");
    ok(new Object() instanceof Object, "new Object() is not an instance of Object");
    ok(([]) instanceof Object, "an array is not an instance of Object");
    ok((function () {}) instanceof Object, "a function is not an instance of Object");
    ok(new Date() instanceof Object, "a date is not an instance of Object");
    ok(/re/ instanceof Object, "a regular expression is not an instance of Object");
    ok(new Error() instanceof Object, "an error is not an instance of Object");
}
