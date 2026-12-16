/*
 * PROJECT:     LiberNT HTML document
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     JS gate pin of the console object in document mode 11 (Wine's es5 console): it has clear and
 *              dirxml, which raise nothing, and it has no table, countReset or timeLog, which raise when
 *              they are called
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
    var e;
    ok(document.documentMode === 11, "the document mode is " + document.documentMode);
    ok(typeof console.clear === "function" && typeof console.dirxml === "function", "console.clear is " + typeof console.clear + " and console.dirxml is " + typeof console.dirxml);
    console.clear();
    console.dirxml(document.body);
    ok(true, "clear and dirxml raise nothing");
    ok(["log", "info", "warn", "error", "debug", "trace", "assert", "count", "dir", "group", "groupCollapsed", "groupEnd", "time", "timeEnd"].every(function (name) {
        return typeof console[name] === "function";
    }), "the other members of the console are functions");
    e = 0;
    try {
        console.table(["1", "2"]);
    } catch (ex) {
        e = 1;
    }
    ok(e === 1, "console.table raised nothing");
    e = 0;
    try {
        console.countReset("1");
    } catch (ex) {
        e = 1;
    }
    ok(e === 1, "console.countReset raised nothing");
    e = 0;
    try {
        console.timeLog("1");
    } catch (ex) {
        e = 1;
    }
    ok(e === 1, "console.timeLog raised nothing");
}
