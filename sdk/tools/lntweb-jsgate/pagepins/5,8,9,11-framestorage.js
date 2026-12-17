/*
 * PROJECT:     LiberNT HTML document
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A localStorage change made in a frame reaches the frame's own storage handler, then storagecommit (documentmode.js storage events)
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
function run_tests() {
    var calls = [], i, modern = document.documentMode >= 9;

    /* the native part answers with a parent window only inside a frame */
    __parentWindow = function () { return {}; };
    window.onstorage = function (e) { calls.push("window" + (modern ? e.key : typeof e)); };
    document.onstorage = function (e) { calls.push("document" + typeof e); };
    document.onstoragecommit = function (e) { calls.push("commit"); };
    localStorage.setItem("a", "1");
    for (i = 0; i < __timers.length; i++)
        __lntFire(__timers[i]);
    ok(calls.join() === (modern ? "windowa,commit" : "documentundefined,commit"), "local change in a frame: " + calls.join());

    calls = [];
    sessionStorage.setItem("b", "1");
    for (; i < __timers.length; i++)
        __lntFire(__timers[i]);
    ok(calls.join() === (modern ? "windowb" : "documentundefined"), "session change in a frame: " + calls.join());
}
