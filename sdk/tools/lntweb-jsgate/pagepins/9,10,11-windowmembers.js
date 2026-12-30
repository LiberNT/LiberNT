/*
 * PROJECT:     LiberNT HTML document
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The members of the window belong to its prototype, the engine leaves none of its own behind (Wine's documentmode.js,
 *              window own props)
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
function run_tests() {
    var names = ["closed", "crypto", "event", "getSelection", "globalThis", "toStaticHTML", "__core-js_shared__"], i, own;

    for (i = 0; i < names.length; i++)
        ok(Object.getOwnPropertyNames(window).indexOf(names[i]) < 0, names[i] + " is a member of the window itself");
    ok(window.closed === false, "closed = " + window.closed);
    ok(typeof getSelection === "function" && typeof toStaticHTML === "function", "the methods are still there");
    document.body.onclick = function () { own = window.event ? window.event.type : "none"; };
    document.body.click();
    ok(own === "click", "window.event in a handler: " + own);
    ok(Object.getOwnPropertyNames(window).indexOf("event") < 0, "an event makes event a member of the window itself");
}
