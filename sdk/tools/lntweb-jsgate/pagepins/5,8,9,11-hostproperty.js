/*
 * PROJECT:     LiberNT HTML document
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A property of an object of the host is read as its value, and a method of it stays callable
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

var __hostGet;

function run_tests() {
    var reads = [], host = __lntHost(4712), method;

    __hostGet = function (name) {
        reads.push(name);
        if (name === "method")
            throw new Error("Member not found.");
        return { text: "/emptyfile", number: 42, flag: false, nothing: null }[name];
    };
    try {
        ok(host.text === "/emptyfile", "host.text = " + typeof host.text);
        ok(typeof host.number === "number" && host["number"] === 42, "host.number = " + typeof host.number);
        ok(host.flag === false, "host.flag = " + typeof host.flag);
        ok(host.nothing === null, "host.nothing = " + typeof host.nothing);
        ok(host.text.length === 10, "host.text.length = " + host.text.length);
        method = host.method;
        ok(typeof method === "function", "typeof host.method = " + typeof method);
        reads = [];
        host.method(1);
        ok(reads.length === 0, "a call read the property: " + reads.join());
    } finally {
        __hostGet = undefined;
    }
}
