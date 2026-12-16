/*
 * PROJECT:     LiberNT HTML document
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     JS gate pin of the JSON object of the window by document mode (Wine's documentmode JS objs):
 *              no JSON below document mode 8, JSON from mode 8 on, in document modes 5, 6, 7 and 8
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
    var v = document.documentMode, has = "JSON" in window;
    ok(has === (v >= 8), "JSON in window is " + has + " in document mode " + v);
    ok((window.JSON !== undefined) === (v >= 8), "window.JSON is " + window.JSON + " in document mode " + v);
    ok((typeof JSON === "undefined") === (v < 8), "typeof JSON is " + typeof JSON + " in document mode " + v);
    if (v >= 8)
        ok(JSON.stringify({ a: 1 }) === "{\"a\":1}" && JSON.parse("[1]").length === 1, "JSON works in document mode " + v);
    ok(Object.prototype.toString.call({}) === "[object Object]", "an object of the script still prints as before");
}
