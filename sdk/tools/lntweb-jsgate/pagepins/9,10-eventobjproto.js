/*
 * PROJECT:     LiberNT HTML document
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     JS gate pin: in the modes 9 and 10 the object of document.createEventObject() leads to
 *              MSEventObj.prototype (Wine's documentmode prototypes), reads [object MSEventObj], has the fields of
 *              an event as its own, and is the window.event a handler sees through fireEvent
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
    var ctor = typeof MSEventObj !== "undefined" ? MSEventObj : null, proto = ctor ? ctor.prototype : null;
    var e = document.createEventObject(), el = document.createElement("div"), seen = null, fired, r;
    ok(proto !== null && Object.getPrototypeOf(e) === proto,
       "the event object leads to MSEventObj.prototype: " + Object.prototype.toString.call(Object.getPrototypeOf(e)));
    ok(proto !== null && Object.getPrototypeOf(proto) === Object.prototype, "which leads to Object.prototype");
    r = Object.prototype.toString.call(e);
    ok(r === "[object MSEventObj]", "it reads [object MSEventObj]: " + r);
    ok(e.type === "" && e.srcElement === null, "of the type \"\" and without a source element: " + e.type + " " + e.srcElement);
    ok(e.keyCode === 0 && e.altKey === false && e.shiftKey === false && e.ctrlKey === false && e.button === 0 && e.clientX === 0,
       "its fields start as those of an event: " + e.keyCode + " " + e.altKey + " " + e.shiftKey + " " + e.ctrlKey + " " + e.button + " " + e.clientX);
    ok(own(e, "keyCode") && own(e, "altKey") && own(e, "type") && own(e, "srcElement"), "the fields are the object's own");
    ok(typeof e.preventDefault !== "function" && typeof e.stopPropagation !== "function", "it has no member of an Event: " + typeof e.preventDefault + " " + typeof e.stopPropagation);
    e.keyCode = 13;
    e.altKey = true;
    ok(e.keyCode === 13 && e.altKey === true, "a page can set its fields: " + e.keyCode + " " + e.altKey);
    document.body.appendChild(el);
    el.onclick = function () { seen = window.event; };
    fired = el.fireEvent("onclick", e);
    ok(fired === true && seen !== null, "fireEvent runs the handler: " + fired + " " + seen);
    ok(seen !== null && seen === e && seen.keyCode === 13 && seen.altKey === true && seen.type === "click" && seen.srcElement === el,
       "with the object as window.event, its fields kept: " + (seen ? seen.keyCode + " " + seen.altKey + " " + seen.type + " " + seen.srcElement : "none"));
}
