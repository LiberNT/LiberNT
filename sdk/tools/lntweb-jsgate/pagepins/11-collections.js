/*
 * PROJECT:     LiberNT HTML document
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     JS gate pin of Map, Set and WeakMap made without new or asked with another object, and of a WeakMap
 *              key that is not an object of the script (Wine's documentmode set_obj, map_obj and weakmap_obj,
 *              and es5 builtin_context): "Invalid calling object" 0x800a13fc, "Object expected" 0x800a138f
 *              with null or undefined, and 0x800a13fd for such a key, in document mode 11
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
function run_tests() {
    try {
        checks();
    } catch (e) {
        ok(false, "exception: " + e);
    }
}

function raises(f) {
    try {
        f();
        return null;
    } catch (e) {
        return e;
    }
}

function checks() {
    var wrong = -2146823172, object = -2146823281, key = -2146823171, good = 0, total = 0, err, set, map, weak, wrongs = [];
    var refused = function (f, number, label) {
        total++;
        err = raises(f);
        if (err !== null && err.name === "TypeError" && err.number === number)
            good++;
        else
            wrongs.push(label + " threw " + (err && err.number));
    };
    [["Set", "add"], ["Map", "set"], ["WeakMap", "set"]].forEach(function (pair) {
        var ctor = window[pair[0]];
        refused(function () { ctor(); }, wrong, pair[0] + "()");
        refused(function () { ctor.prototype[pair[1]].call({}, 1, 2); }, wrong, pair[0] + ".prototype." + pair[1] + ".call({})");
        refused(function () { ctor.prototype.clear.call(5); }, wrong, pair[0] + ".prototype.clear.call(5)");
        refused(function () { ctor.prototype.has.call(null, 1); }, object, pair[0] + ".prototype.has.call(null)");
        refused(function () { ctor.prototype.has.call(undefined, 1); }, object, pair[0] + ".prototype.has.call(undefined)");
        refused(function () { ctor.prototype.has.call(external.nullDisp, 1); }, object, pair[0] + ".prototype.has.call(nullDisp)");
    });
    set = new Set();
    map = new Map();
    weak = new WeakMap();
    ok(set instanceof Set && map instanceof Map && weak instanceof WeakMap && Object.getPrototypeOf(set) === Set.prototype, "the collections are made with new");
    refused(function () { weak.set("test", 1); }, key, "set('test', 1)");
    refused(function () { weak.set(42, 1); }, key, "set(42, 1)");
    refused(function () { weak.set(null, 1); }, key, "set(null, 1)");
    refused(function () { weak.set(__lntHost(777), 1); }, key, "set(a host object, 1)");
    ok(good === total, "the collections refuse what Windows 11 refuses in " + good + " of " + total + " cases: " + wrongs.join("; "));
    set.add(3);
    set.add(0);
    var zeroBefore = set.has(-0);
    set.add(-0);
    map.set("a", 1);
    map.set("a", 2);
    ok(set.has(3) && set.size === 3 && zeroBefore === false && set.has(-0) === true && map.get("a") === 2 && map.size === 1, "and a Set and a Map work as before");
    weak.set(map, 5);
    var kept = weak.get(map) === 5 && weak.has(map);
    weak.delete(map);
    ok(kept && !weak.has(map) && weak.get({}) === undefined, "and a WeakMap takes the objects of the script");
}
