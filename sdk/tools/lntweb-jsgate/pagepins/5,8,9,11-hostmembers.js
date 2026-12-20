/*
 * PROJECT:     LiberNT HTML document
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Members of a host object come and go, and a replaced member of the window reads as its replacement
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
var __hostGet, __hostKind;

function run_tests() {
    var members = {}, host = __lntHost(4713), thrown, replaced;

    __hostKind = function (name) { return name === "refused" ? (members.refused ? 2 : 3) : name in members ? 3 : 0; };
    __hostGet = function (name) {
        if (!(name in members))
            throw new Error("Object doesn't support property or method '" + name + "'");
        if (name === "refused" && members.refused)
            throw new Error("Permission denied");
        return members[name];
    };
    try {
        ok(host.late === undefined && !("late" in host), "a member that is not there: " + typeof host.late);
        members.late = 5;
        ok("late" in host, "the new member is not seen");
        ok(host.late === 5, "host.late = " + String(host.late));
        delete members.late;
        ok(host.late === undefined, "the member of before reads as " + typeof host.late);
        ok(!("late" in host), "the member of before is still seen");
        members.refused = 0;
        ok(host.refused === 0, "host.refused = " + String(host.refused));
        members.refused = 1;
        try { replaced = host.refused; } catch (e) { thrown = e.message; }
        ok(thrown === "Permission denied", "the refused read gave " + typeof replaced + ", error " + thrown);
    } finally {
        __hostGet = __hostKind = undefined;
    }

    __lntBridge(window, "IHTMLWindow2", "Option", 2, [undefined]);
    ok(__lntBridge(window, "IHTMLWindow2", "Option", 1, []) === undefined, "Option was not replaced");
    ok(__lntFactory("Option") === undefined, "the factory of Option was not replaced");
    __lntBridge(window, "IHTMLWindow2", "Image", 2, [7]);
    ok(__lntFactory("Image") === 7, "the factory of Image was not replaced");
}
