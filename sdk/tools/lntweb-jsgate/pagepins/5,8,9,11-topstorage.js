/*
 * PROJECT:     LiberNT HTML document
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A localStorage change made in the top page is told to it by storagecommit only (documentmode.js storage events)
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
function run_tests() {
    var calls = [], i;

    window.onstorage = function () { calls.push("window"); };
    document.onstorage = function () { calls.push("document"); };
    document.onstoragecommit = function () { calls.push("commit"); };
    localStorage.setItem("a", "1");
    for (i = 0; i < __timers.length; i++)
        __lntFire(__timers[i]);
    ok(calls.join() === "commit", "local change in the top page: " + calls.join());
}
