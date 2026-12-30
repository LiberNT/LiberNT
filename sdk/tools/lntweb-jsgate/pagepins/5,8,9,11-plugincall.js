/*
 * PROJECT:     LiberNT HTML document
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     the call of a method of a control through its object element is one call, not the read of a property first (activex.c test_flash_ax)
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
function run_tests() {
    var reads = [], element = document.createElement("object");

    __plugin = function () { return __lntHost(4713); };
    __hostGet = function (name) {
        reads.push(name);
        return name === "number" ? 42 : undefined;
    };
    try {
        element.classid = "clsid:178fc163-f585-4e24-9c13-4bb7f6680746";
        ok(element.number === 42, "element.number = " + element.number);
        reads = [];
        element.scriptCall();
        ok(reads.length === 0, "a call read the property: " + reads.join());
        element["scriptCall"](1);
        ok(reads.length === 0, "an indexed call read the property: " + reads.join());
    } finally {
        __plugin = __hostGet = undefined;
    }
}
