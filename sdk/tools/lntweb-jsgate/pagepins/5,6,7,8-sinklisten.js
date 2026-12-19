/*
 * PROJECT:     LiberNT HTML document
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     JS gate pin of the connection points of the host in the document modes 5 to 8 (the guest, Wine's
 *              events suite: doccp_onclick, invoke_onclick and the like): __lntSinkListen adds the listener
 *              that tells the host of an event, although addEventListener is a host object there
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
var __sinkCalls = [];

function run_tests() {
    try {
        checks();
    } catch (e) {
        ok(false, "exception: " + e);
    }
}

function checks() {
    var div = document.createElement("div");
    var called = function (handle, type) { return __sinkCalls.indexOf(handle + ":" + type) >= 0; };
    document.body.appendChild(div);
    var ref = __lntRef(div);
    ok(typeof document.addEventListener === "object", "addEventListener is a host object in this mode: " + typeof document.addEventListener);
    __lntSinkListen(ref);
    __lntSinkListen(0);
    div.click();
    ok(called(ref, "click"), "the connection point of the host on an element is told of the element's click: " + __sinkCalls.join(" "));
    ok(called(0, "click"), "and the one on the document is told of a click that reaches it: " + __sinkCalls.join(" "));
    __sinkCalls.length = 0;
    __lntSinkListen(ref);
    div.click();
    ok(__sinkCalls.length === 2, "a second call adds no second listener: " + __sinkCalls.length + " calls");
    ok(!called(ref, "propertychange"), "and nothing is told without an event");
}
