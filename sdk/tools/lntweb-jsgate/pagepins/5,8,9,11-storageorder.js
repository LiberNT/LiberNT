/*
 * PROJECT:     LiberNT HTML document
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The windows of the frames take a storage event before the top page and before storagecommit, whoever made the change (documentmode.js storage events)
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
function run_tests() {
    var calls = [], i = __timers.length, external = __lnt.external, area;

    function fire() {
        for (; i < __timers.length; i++)
            __lntFire(__timers[i]);
    }

    __lnt.messagePosted = function () { calls.push("posted"); };
    __lnt.messageHandled = function (delivered, running) { calls.push("handled" + delivered + running); };
    __lnt.external = function (op, handle, code) {
        if (op === 20) {
            calls.push("broadcast");
            area = /^__lntStorageNotify\((?:true|false),("[^"]*")/.exec(code)[1];
        }
        return external.apply(this, arguments);
    };
    window.onstorage = function () { calls.push("storage"); };
    if (document.documentMode < 9)
        document.onstorage = window.onstorage;
    document.onstoragecommit = function () { calls.push("commit"); };

    sessionStorage.setItem("a", "1");
    fire();
    ok(calls.join() === "broadcast,storage", "a change of the top page: " + calls.join());

    calls = [];
    (0, eval)("__lntStorageNotify(false, " + area + ", 'a', null, '1', 'http://x/', true)");
    fire();
    ok(calls.join() === "storage", "a change of another window told to the top page: " + calls.join());

    calls = [];
    (0, eval)("__lntStorageNotify(false, " + area + ", 'a', null, '1', 'http://x/', false)");
    fire();
    ok(calls.join() === "posted,handled11,storage,handled00", "a change of another window told to a frame: " + calls.join());
}
