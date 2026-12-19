/*
 * PROJECT:     LiberNT HTML document
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A frame posts its own storage event before it tells the other windows of the change (documentmode.js storage events)
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
function run_tests() {
    var calls = [], i = __timers.length, external = __lnt.external;

    __lnt.messagePosted = function () { calls.push("posted"); };
    __lnt.messageHandled = function (delivered, running) { calls.push("handled" + delivered + running); };
    __lnt.external = function (op) {
        if (op === 20)
            calls.push("broadcast");
        return external.apply(this, arguments);
    };
    __parentWindow = function () { return {}; };
    window.onstorage = function () { calls.push("storage"); };
    if (document.documentMode < 9)
        document.onstorage = window.onstorage;
    document.onstoragecommit = function () { calls.push("commit"); };

    localStorage.setItem("a", "1");
    for (; i < __timers.length; i++)
        __lntFire(__timers[i]);
    ok(calls.join() === "posted,broadcast,handled11,storage,handled00,commit", "a change of a frame: " + calls.join());
}
