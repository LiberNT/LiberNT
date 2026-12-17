/*
 * PROJECT:     LiberNT HTML document
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     JS gate pin of createControlRange as measured on Windows 11 on 2026-12-13: HTMLElement.prototype owns it
 *              from the mode 9 on; an element in the document answers an object with no own member whose prototype is
 *              ControlRangeCollection.prototype with its measured members and answers; outside the document null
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
    var own = function (o, k) { return Object.prototype.hasOwnProperty.call(o, k); };
    var order = "length,add,addElement,execCommand,item,queryCommandEnabled,queryCommandIndeterm,queryCommandState,queryCommandSupported,queryCommandText,queryCommandValue,remove,scrollIntoView,select";
    var body = document.body, el = document.createElement("div"), input = document.createElement("input"), r, s, k, d, n, text = "", list = "", bad = "";
    ok(own(HTMLElement.prototype, "createControlRange") && typeof body.createControlRange === "function",
       "HTMLElement.prototype owns createControlRange: " + typeof body.createControlRange);
    r = body.createControlRange();
    text = typeof r + " " + Object.prototype.toString.call(r);
    ok(typeof r === "object" && r !== null && Object.prototype.toString.call(r) === "[object ControlRangeCollection]", "a ControlRangeCollection: " + text);
    ok(Object.getOwnPropertyNames(r).length === 0, "the object has no own member: " + Object.getOwnPropertyNames(r));
    ok(r.length === 0, "of the length 0: " + r.length);
    s = body.createControlRange();
    ok(Object.getPrototypeOf(r) === ControlRangeCollection.prototype && Object.getPrototypeOf(s) === ControlRangeCollection.prototype, "two ranges share ControlRangeCollection.prototype");
    ok(own(ControlRangeCollection.prototype, "constructor") && ControlRangeCollection.prototype.constructor === ControlRangeCollection, "the constructor is an own member of the prototype");
    for (k in r)
        list += (list ? "," : "") + k;
    ok(list === order, "for-in of the range lists the members in the measured order: " + list);
    s = Object.getPrototypeOf(ControlRangeCollection.prototype);
    for (k in s)
        bad += " " + k;
    ok(bad === "", "the prototype of the prototype has no enumerable member:" + bad);
    s = body.createControlRange();
    r.add(el);
    ok(r.length === 1, "add makes the length 1: " + r.length);
    ok(r.item(0) === el, "item(0) answers the element itself");
    n = 0;
    try { r.item(5); } catch (e) { n = e.number >>> 0; }
    ok(n === 0x80020003, "item(5) throws Member not found: " + n);
    r.add(input);
    ok(r.length === 2, "add of an input makes the length 2: " + r.length);
    r.remove(el);
    ok(r.length === 1, "remove takes the element off: " + r.length);
    r.remove(input);
    ok(r.length === 0, "and a second one too: " + r.length);
    ok(r.addElement(el) === undefined && r.length === 1, "addElement answers undefined and adds: " + r.length);
    ok(r.execCommand("bold") === false, "execCommand('bold') answers false: " + r.execCommand("bold"));
    ok(r.queryCommandEnabled("bold") === false && r.queryCommandIndeterm("bold") === false && r.queryCommandState("bold") === false && r.queryCommandValue("bold") === false,
       "Enabled, Indeterm, State and Value of bold answer false");
    ok(r.queryCommandSupported("bold") === true, "Supported of bold answers true: " + r.queryCommandSupported("bold"));
    ok(r.queryCommandText("bold") === "", "Text of bold answers the empty string: " + r.queryCommandText("bold"));
    ok(r.queryCommandSupported("nosuch") === false, "Supported of an unknown command answers false: " + r.queryCommandSupported("nosuch"));
    n = 0;
    try { r.queryCommandEnabled("nosuch"); } catch (e) { n = e.number >>> 0; }
    ok(n === 0x800a0100, "Enabled of an unknown command throws This command is not supported: " + n);
    n = 0;
    try { r.queryCommandValue("nosuch"); } catch (e) { n = e.number >>> 0; }
    ok(n === 0x800a0100, "Value of an unknown command throws it too: " + n);
    n = 0;
    try { r.queryCommandText("nosuch"); } catch (e) { n = e.number >>> 0; }
    ok(n === 0x800a0100, "Text of an unknown command throws it too: " + n);
    n = 0;
    try { r.queryCommandText(); } catch (e) { n = e.number >>> 0; }
    ok(n === 0x8000ffff, "queryCommandText without an argument throws Argument not optional: " + n);
    r = body.createControlRange();
    n = 0;
    try { r.select(); } catch (e) { n = e.number; }
    ok(n === 0x4005, "select() throws Unspecified error, as in a page that is not selected: " + n);
    ok(r.scrollIntoView() === undefined, "scrollIntoView() answers undefined: " + r.scrollIntoView());
    ok(r.execCommand("bold") === false, "execCommand('bold') answers false: " + r.execCommand("bold"));
    document.body.appendChild(el);
    r = el.createControlRange();
    ok(r !== null && Object.prototype.toString.call(r) === "[object ControlRangeCollection]", "on an element in the document too: " + Object.prototype.toString.call(r));
    r = document.createElement("div").createControlRange();
    ok(r === null, "on an element outside the document: " + r);
}
