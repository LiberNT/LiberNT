/*
 * PROJECT:     LiberNT HTML document
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A storage event gives empty strings for the values that are missing, and from mode 10 on a message keeps the type of
 *              its data, before it is a string (Wine's documentmode.js, storage events and postMessage)
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
function run_tests() {
    var log = [], commits = [], data;

    window.onstorage = function (e) { log.push(typeof e.key + "'" + e.key + "'" + e.oldValue + "'" + e.newValue + "'"); };
    document.onstoragecommit = function (e) { commits.push(e.key + "'" + e.oldValue + "'" + e.newValue + "'"); };
    window.onmessage = function (e) { data = e.data; };
    sessionStorage.setItem("a", "1");
    sessionStorage.removeItem("a");
    sessionStorage.setItem("a", "2");
    sessionStorage.clear();
    localStorage.setItem("b", "1");
    window.postMessage(10, "*");
    while (__timers.length)
        __lntFire(__timers.shift());
    ok(log.join() === "string'a''1',string'a'1'',string'a''2',string''''", "the storage events: " + log.join());
    ok(commits.join() === "'''", "the storagecommit event: " + commits.join());
    ok(data === (document.documentMode < 10 ? "10" : 10), "the data of the message: " + typeof data + " " + data);
}
