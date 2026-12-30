/*
 * PROJECT:     LiberNT HTML document
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     JS gate pin of the members on the prototypes of the performance objects in document mode 11 (Wine's
 *              es5 perf toJSON): a data member read on the prototype itself is of the type unknown and raises when
 *              it is used, and the JSON forms keep their own lists
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
function run_tests() {
    try {
        checks();
    } catch (e) {
        ok(false, "exception: " + e);
    }
}

/* whether f() raises TypeError "Invalid calling object" (0x8000ffff) */
function refuses(f) {
    try {
        f();
        return false;
    } catch (e) {
        return e.name === "TypeError" && e.message === "Invalid calling object" && e.number === -2147418113;
    }
}

function checks() {
    var perf = window.performance, pp = Object.getPrototypeOf(perf), pn = Object.getPrototypeOf(perf.navigation), pt = Object.getPrototypeOf(perf.timing);
    var timing = "navigationStart,unloadEventStart,unloadEventEnd,redirectStart,redirectEnd,fetchStart,domainLookupStart,domainLookupEnd,connectStart,connectEnd,requestStart,responseStart,responseEnd,domLoading,domInteractive,domContentLoadedEventStart,domContentLoadedEventEnd,domComplete,loadEventStart,loadEventEnd,msFirstPaint";
    var removed = [[perf, pp, "timing", "timing"], [perf.navigation, pn, "type", "type"], [perf.timing, pt, "unloadEventStart", "unloadEventStart"]];
    var i, good, proto, name, json, value, desc, holder, text;
    ok(document.documentMode === 11 && Object.getPrototypeOf(perf.timing) === PerformanceTiming.prototype && perf.timing instanceof PerformanceTiming,
       "performance.timing has PerformanceTiming.prototype");
    good = 0;
    if (typeof pp.navigation === "unknown") good++;
    if (typeof pp.timing === "unknown") good++;
    if (typeof pt.navigationStart === "unknown") good++;
    if (typeof pt.fetchStart === "unknown") good++;
    if (typeof pn.redirectCount === "unknown") good++;
    if (typeof pn.type === "unknown") good++;
    ok(good === 6, "a data member read on the prototype itself is of the type unknown in " + good + " of 6 cases");
    good = 0;
    good += refuses(function () { return "" + pp.navigation; });
    good += refuses(function () { return pt.navigationStart === undefined; });
    good += refuses(function () { return pt.fetchStart == null; });
    good += refuses(function () { return +pt.fetchStart; });
    desc = Object.getOwnPropertyDescriptor(pt, "navigationStart");
    good += desc.get instanceof Function && desc.enumerable && desc.configurable && refuses(function () { return desc.get.call(pt); });
    good += refuses(function () { return desc.get.call({}); });
    ok(good === 6, "any use of such a value, and the getter with the prototype or another object, raises Invalid calling object in " + good + " of 6 cases");
    ok(Object.keys(perf.timing.toJSON()).length === 21 && Object.keys(perf.timing).length === 0 && Object.keys(perf.navigation).length === 0,
       "the timing and the navigation have no own enumerable member: " + Object.keys(perf.timing).join(",") + " " + Object.keys(perf.navigation).join(","));
    ok(typeof pp.toJSON === "function" && typeof pt.toJSON === "function" && typeof pt.toString === "function", "toJSON and toString on the prototypes are functions");
    good = 0;
    for (i = 0; i < removed.length; i++) {
        holder = removed[i][0];
        proto = removed[i][1];
        name = removed[i][2];
        value = holder[name];
        desc = Object.getOwnPropertyDescriptor(proto, name);
        if (delete proto[name] && !(name in holder) && typeof proto[name] === "undefined" && typeof holder[name] === "undefined") {
            json = holder.toJSON();
            if (Object.prototype.hasOwnProperty.call(json, name) && (name === "timing" ? typeof json.timing.navigationStart === "number" : json[name] === value))
                good++;
        }
        Object.defineProperty(proto, name, desc);
        if (holder[name] !== value)
            good -= 10;
    }
    ok(good === removed.length, "a member deleted from the prototype is gone from the object, and its JSON form keeps it, in " + good + " of " + removed.length + " cases");
    json = perf.timing.toJSON();
    text = Object.keys(json).join(",");
    ok(text === timing && Object.getPrototypeOf(json) === Object.prototype, "the JSON form of the timing lists its 21 members in the measured order: " + text.slice(0, 60));
    ok(Object.keys(perf.navigation.toJSON()).join(",") === "redirectCount,type" && JSON.stringify(perf.navigation) === '{"redirectCount":0,"type":0}' &&
       Object.getPrototypeOf(perf.navigation.toJSON()) === Object.prototype, "the JSON form of the navigation: " + JSON.stringify(perf.navigation));
    Object.defineProperty(perf, "foobar", { writable: true, enumerable: true, configurable: true, value: 1 });
    Object.defineProperty(pp, "barfoo", { writable: true, enumerable: true, configurable: true, value: 3 });
    json = perf.toJSON();
    text = Object.keys(json).join(",");
    delete perf.foobar;
    delete pp.barfoo;
    ok(text === "timing,navigation" && Object.getPrototypeOf(json) === Object.prototype && typeof json.navigation === "object" &&
       Object.getPrototypeOf(json.navigation) === Object.prototype && typeof json.navigation.redirectCount === "number" && !("toJSON" in json.navigation) &&
       !("now" in json) && !("foobar" in json) && !("barfoo" in json), "the JSON form of the performance holds the timing and the navigation only: " + text);
    text = JSON.stringify(perf);
    ok(text.indexOf('{"timing":{') === 0 && text.indexOf('"navigation":{') > 0, "the performance is written as the timing and the navigation: " + text.slice(0, 40));
}
