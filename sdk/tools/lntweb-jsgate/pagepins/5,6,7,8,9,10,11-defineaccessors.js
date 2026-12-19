/*
 * PROJECT:     LiberNT HTML document
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     JS gate pin of __defineGetter__ and __defineSetter__ by document mode (Wine's documentmode
 *              __defineGetter__ and __defineSetter__): neither is a member of an object below document mode 11,
 *              and from mode 11 on __defineGetter__ makes a getter, in document modes 5, 6, 7, 8, 9, 10 and 11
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
    var v = document.documentMode, x = {};
    ok((x.__defineGetter__ === undefined) === (v < 11), "x.__defineGetter__ is " + x.__defineGetter__ + " in document mode " + v);
    ok(("__defineGetter__" in Object) === (v >= 11), "__defineGetter__ in Object is " + ("__defineGetter__" in Object) + " in document mode " + v);
    ok((x.__defineSetter__ === undefined) === (v < 11), "x.__defineSetter__ is " + x.__defineSetter__ + " in document mode " + v);
    ok(("__defineSetter__" in Object) === (v >= 11), "__defineSetter__ in Object is " + ("__defineSetter__" in Object) + " in document mode " + v);
    if (v >= 11) {
        ok(Object.prototype.hasOwnProperty("__defineGetter__"), "__defineGetter__ is not a property of Object.prototype");
        x.__defineGetter__("foo", function () { return "wine"; });
        ok(x.foo === "wine", "x.foo = " + x.foo);
    }
    ok(x.toString() === "[object Object]", "an object of the script still prints as before");
}
