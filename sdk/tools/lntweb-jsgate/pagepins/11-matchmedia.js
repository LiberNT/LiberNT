/*
 * PROJECT:     LiberNT HTML document
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     JS gate pin of matchMedia in document mode 11 (Wine's es5 matchMedia, and Windows 11 at a view of
 *              784 by 561, read here at 800 by 600): the text of a query as it is written back, the answer by the
 *              view, the members of the list, and a listener told when the view changes the answer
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
    var err, list, i, good, wrong, forms, none, m, proto, calls = [], handler, second, count = 0, names, desc;
    err = raises(function () { window.matchMedia(""); });
    ok(err !== null && err.name === "Error" && err.message === "Invalid argument." && err.number === -2147024809,
       "matchMedia('') raises " + (err && err.message) + " " + (err && err.number));
    err = raises(function () { window.matchMedia("   "); });
    ok(err !== null && err.name === "Error" && err.number === -2147024809, "matchMedia with spaces only raises Invalid argument: " + (err && err.number));
    err = raises(function () { window.matchMedia(); });
    ok(err !== null && err.name === "TypeError" && err.message === "Argument not optional" && err.number === -2147418113,
       "matchMedia with no argument raises Argument not optional: " + (err && err.message));
    none = [window.matchMedia(undefined), window.matchMedia(null)];
    ok(none[0].media === "unknown" && none[1].media === "unknown" && none[0].matches === false && none[1].matches === false, "no query given says unknown and matches nothing");
    ok(window.matchMedia(42).media === "not all" && window.matchMedia({}).media === "not all" && window.matchMedia(42).matches === false, "a number and a plain object are not all");
    ok(window.matchMedia(true).media === "unknown" && window.matchMedia(false).media === "unknown" && window.matchMedia(new String("screen")).media === "screen" &&
       typeof window.matchMedia("screen").media === "string", "true and false are no query, a String object is its text");
    ok(window.matchMedia({ toString: function () { return "(max-width: 0px)"; } }).media === "all and (max-width:0px)", "an object with a toString is read as its text");
    err = raises(function () { window.matchMedia.call({}, "screen"); });
    ok(err !== null && err.name === "TypeError" && err.message === "Invalid calling object" && err.number === -2147418113 && window.matchMedia.call(window, "screen").media === "screen",
       "another object as the window is refused, the window is not: " + (err && err.message));
    forms = [
        ["(max-width: 600px)", "all and (max-width:600px)", false], ["screen and (max-width: 600px)", "screen and (max-width:600px)", false],
        ["(min-width: 100px)", "all and (min-width:100px)", true], ["screen", "screen", true], ["print", "print", false], ["all", "all", true],
        ["only screen", "only screen", true], ["not screen", "not screen", false], ["garbage", "unknown", false], ["speech", "unknown", false],
        ["(unknown)", "not all", false], ["(color)", "all and (color)", true], ["(color: 8)", "all and (color:8)", true], ["(color: 24)", "all and (color:24)", false],
        ["(max-width: 600PX)", "all and (max-width:600px)", false], ["(max-width: 600pt)", "all and (max-width:600pt)", true], ["(MAX-WIDTH: 600px)", "all and (max-width:600px)", false],
        ["screen, print", "screen, print", true], ["(max-width: 600px) and (min-width: 100px)", "all and (max-width:600px) and (min-width:100px)", false],
        ["SCREEN", "screen", true], [" screen ", "screen", true], ["all and (color)", "all and (color)", true], ["not all and (color)", "not all and (color)", false],
        ["only screen and (color)", "only screen and (color)", true], ["(orientation: landscape)", "all and (orientation:landscape)", true],
        ["(orientation: portrait)", "all and (orientation:portrait)", false], ["(aspect-ratio: 4/3)", "all and (aspect-ratio:4 / 3)", true],
        ["(aspect-ratio: 16/9)", "all and (aspect-ratio:16 / 9)", false], ["(resolution: 96dpi)", "all and (resolution:96dpi)", true],
        ["(resolution: 1dppx)", "not all", false], ["(resolution)", "all and (resolution)", true], ["(aspect-ratio)", "all and (aspect-ratio)", true],
        ["(orientation)", "all and (orientation)", true], ["(monochrome)", "all and (monochrome)", false], ["(grid)", "all and (grid)", false],
        ["(width)", "all and (width)", true], ["(height)", "all and (height)", true], ["(device-width)", "all and (device-width)", true],
        ["(device-height)", "all and (device-height)", true], ["(device-aspect-ratio)", "all and (device-aspect-ratio)", true], ["(color-index)", "all and (color-index)", false],
        ["(max-width: 600em)", "all and (max-width:600em)", true], ["(max-width: 600rem)", "all and (max-width:600rem)", true], ["(max-width: 600vh)", "all and (max-width:600vh)", false],
        ["(max-width: 600%)", "all and (max-width:600px)", false], ["(max-width: 1e2px)", "all and (max-width:100px)", false], ["(max-width: +600px)", "all and (max-width:600px)", false],
        ["(max-width: 600.5px)", "all and (max-width:600.5px)", false], ["(max-width: 600.0px)", "all and (max-width:600px)", false],
        ["screen and (max-width: 600px) and (color)", "screen and (max-width:600px) and (color)", false],
        ["screen and (min-width: 100px) and (max-width: 600px)", "screen and (max-width:600px) and (min-width:100px)", false],
        ["(orientation: landscape) and (orientation: portrait)", "all and (orientation:portrait)", false],
        ["tv", "tv", false], ["handheld", "handheld", false], ["aural", "aural", false], ["braille", "braille", false], ["embossed", "embossed", false],
        ["projection", "projection", false], ["tty", "tty", false], ["screen and (RESOLUTION: 96DPI)", "screen and (resolution:96dpi)", true],
        ["(min-resolution: 96dpi)", "all and (min-resolution:96dpi)", true], ["(max-resolution: 96dpi)", "all and (max-resolution:96dpi)", true],
        ["(min-resolution: 97dpi)", "all and (min-resolution:97dpi)", false], ["(min-color: 8)", "all and (min-color:8)", true], ["(monochrome: 0)", "all and (monochrome:0)", true],
        ["(grid: 0)", "all and (grid:0)", true], ["(grid: 1)", "all and (grid:1)", false], ["(width: 800px)", "all and (width:800px)", true],
        ["(height: 600px)", "all and (height:600px)", true], ["(device-width: 800px)", "all and (device-width:800px)", true], ["(max-width: 600px),", "all and (max-width:600px)", false],
        ["(min--mox)", "not all", false], ["(-ms-viewport-width: 400px)", "not all", false], ["(max-width: 600px) or (min-width: 100px)", "not all", false],
        ["(max-width: 600 px)", "not all", false], ["(max-width: 600)", "not all", false], ["(max-width: abc)", "not all", false], ["(max-width: 600px) and", "not all", false],
        ["and (max-width: 600px)", "not all", false], ["screen and", "not all", false], ["(max-width: -5px)", "not all", false], ["(not (color))", "not all", false],
        ["(max-width: 600px) and (not (color))", "not all", false], ["(color: 8.5)", "not all", false], ["3d-glasses", "not all", false],
        ["(color) and (max-width: 600px)", "all and (max-width:600px) and (color)", false],
        ["(max-width: 600px) and (orientation: landscape)", "all and (orientation:landscape) and (max-width:600px)", false],
        ["(min-width: 100px) and (max-width: 200px) and (min-height: 100px) and (max-height: 200px)", "all and (max-width:200px) and (min-width:100px) and (max-height:200px) and (min-height:100px)", false],
        ["all and (grid) and (resolution) and (monochrome) and (color-index) and (color) and (device-aspect-ratio) and (aspect-ratio) and (device-height) and (device-width) and (min-height: 100px) and (max-height: 200px) and (min-width: 100px) and (max-width: 600px) and (orientation: landscape)",
         "all and (orientation:landscape) and (max-width:600px) and (min-width:100px) and (max-height:200px) and (min-height:100px) and (device-width) and (device-height) and (aspect-ratio) and (device-aspect-ratio) and (color) and (color-index) and (monochrome) and (resolution) and (grid)", false],
        ["(min-width: 100px) and (min-width: 200px) and (min-width: 50px)", "all and (min-width:50px)", true],
        ["(color) and (width), (width) and (color)", "all and (width) and (color), all and (width) and (color)", true],
        ["screen and (color) and (width)", "screen and (width) and (color)", true],
        ["only screen and (color) and (orientation: portrait)", "only screen and (orientation:portrait) and (color)", false],
        ["(max-width: 600vw)", "all and (max-width:600vw)", false], ["(max-width: 600vmin)", "all and (max-width:600vmin)", false],
        ["(max-width: 600vmax)", "not all", false], ["(max-width: 600ex)", "all and (max-width:600ex)", true], ["(max-width: 600ch)", "all and (max-width:600ch)", true],
        ["[max-width: 600px]", "not all", false], ["\t(max-width: 600px)\n", "all and (max-width:600px)", false],
        ["(max-width:600px)AND(min-width:100px)", "not all", false], ["screen AND (color)", "screen and (color)", true],
        ["(max-width: 600px), (min-width: 100px)", "all and (max-width:600px), all and (min-width:100px)", true],
        ["(min-width: 100px) ,screen", "all and (min-width:100px), screen", true], ["all,(color)", "all, all and (color)", true]
    ];
    good = 0;
    wrong = "";
    for (i = 0; i < forms.length; i++) {
        list = window.matchMedia(forms[i][0]);
        if (list.media === forms[i][1] && list.matches === forms[i][2])
            good++;
        else
            wrong += " [" + forms[i][0] + " => " + list.media + ", " + list.matches + "]";
    }
    ok(good === forms.length, "a query is written back and answered as on Windows 11 in " + good + " of " + forms.length + " cases:" + wrong);
    m = window.matchMedia("(max-width: 50px)");
    names = Object.getOwnPropertyNames(Object.getPrototypeOf(m));
    desc = Object.getOwnPropertyDescriptor(Object.getPrototypeOf(m), "media");
    ok(!("onchange" in m) && Object.keys(m).length === 0 && names.join(",") === "constructor,matches,media,addListener,removeListener" &&
       desc.get instanceof Function && desc.set === undefined && desc.enumerable && desc.configurable,
       "the members of a list are on its prototype, and it has none of its own: " + names.join(",") + " / " + Object.keys(m).join(","));
    ok("" + m === "[object MediaQueryList]" && m instanceof MediaQueryList && m instanceof Object && window.matchMedia("(max-width: 50px)") !== m &&
       typeof m.addListener === "function" && typeof m.removeListener === "function" && typeof m.addEventListener === "undefined" &&
       typeof m.removeEventListener === "undefined" && typeof m.dispatchEvent === "undefined", "the list is a MediaQueryList with the two methods only");
    m.matches = "written";
    ok(m.matches === false, "a put on matches changes nothing: " + m.matches);
    proto = Object.getPrototypeOf(m);
    desc = Object.getOwnPropertyDescriptor(proto, "matches");
    good = (typeof proto.matches === "unknown") + (typeof proto.media === "unknown");
    wrong = "";
    [[function () { return "" + proto.matches; }, "text"], [function () { return proto.matches === undefined; }, "compare"], [function () { return proto.media == null; }, "null"]].forEach(function (one) {
        err = raises(one[0]);
        if (err !== null && err.message === "Invalid calling object" && err.number === -2147418113)
            good++;
        else
            wrong += " use(" + one[1] + ")";
    });
    [["media", {}], ["media", proto], ["media", undefined], ["media", null], ["matches", {}], ["matches", undefined]].forEach(function (one) {
        err = raises(function () { return Object.getOwnPropertyDescriptor(proto, one[0]).get.call(one[1]); });
        if (err !== null && err.name === "TypeError" && err.message === "Invalid calling object" && err.number === -2147418113)
            good++;
        else
            wrong += " " + one[0] + "/" + (one[1] === null ? "null" : one[1] === undefined ? "undefined" : one[1] === proto ? "prototype" : "object");
    });
    ok(good === 11 && desc.get instanceof Function && desc.set === undefined && desc.enumerable && desc.configurable,
       "the accessors read on the prototype are of the type unknown, and any other read raises Invalid calling object in " + good + " of 11 cases:" + wrong);
    handler = function (e) {
        calls.push((this === window ? "window" : "" + this) + ":" + (e === m ? "mql" : "" + e) + ":" + m.matches);
    };
    second = function (e) {
        count++;
    };
    err = raises(function () { m.addListener(); });
    ok(err !== null && err.name === "TypeError" && err.message === "Argument not optional" && err.number === -2147418113,
       "addListener with no argument raises Argument not optional: " + (err && err.message));
    ok(m.addListener(null) === undefined && m.addListener(42) === undefined && m.addListener("listener") === undefined && m.addListener(handler) === undefined &&
       m.addListener(handler) === undefined && m.addListener(second) === undefined && calls.length === 0, "addListener returns undefined and tells nothing without a change");
    external.setViewSize(20, 20);
    ok(m.matches === true && window.innerWidth === 20 && window.innerHeight === 20, "the view is 20 by 20 and the list matches: " + m.matches + ", " + window.innerWidth);
    ok(calls.length === 1 && calls[0] === "window:mql:true" && count === 1, "each listener is told once of the change, with the window and the list: " + calls.join(" | ") + ", " + count);
    external.setViewSize(120, 120);
    ok(m.matches === false && calls.length === 2 && calls[1] === "window:mql:false" && count === 2, "and again when the view no longer matches: " + calls.join(" | "));
    external.setViewSize(121, 120);
    ok(calls.length === 2 && count === 2, "a view that does not change the answer tells nothing");
    ok(m.removeListener(handler) === undefined && m.removeListener(handler) === undefined && m.removeListener(null) === undefined && m.removeListener("listener") === undefined,
       "removeListener returns undefined");
    err = raises(function () { m.removeListener(); });
    ok(err !== null && err.name === "TypeError" && err.message === "Argument not optional" && err.number === -2147418113 &&
       m.removeListener(42) === undefined && m.removeListener("x") === undefined && m.removeListener(second) === undefined &&
       m.addListener(second) === undefined && m.removeListener(second) === undefined && m.addListener(second) === undefined,
       "removeListener raises without an argument as addListener does, and returns undefined otherwise: " + (err && err.message));
    external.setViewSize(20, 20);
    ok(calls.length === 2 && count === 3, "a removed listener is told nothing, the other one is: " + calls.length + ", " + count);
    external.setViewSize(800, 600);
    ok(window.innerWidth === 800 && window.innerHeight === 600 && m.matches === false && calls.length === 2 && count === 4, "the view is as it was: " + window.innerWidth + ", " + count);
}
