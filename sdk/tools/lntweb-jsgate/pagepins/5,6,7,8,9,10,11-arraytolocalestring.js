/*
 * PROJECT:     LiberNT HTML document
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     JS gate pin of Array.prototype.toLocaleString as Windows 11 gives it, the same in the document
 *              modes 5 to 11: the parts joined by the list separator and a space; an object asked by its own
 *              toLocaleString without the arguments; a primitive as it is, a number in the old text; a hole,
 *              null and undefined empty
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
    var n = Array.prototype.toLocaleString, call = Function.prototype.call;
    var mode = +((/Ie=(\d+)/.exec(document.getElementsByTagName("meta")[0].content) || [, 5])[1]), legacy = mode < 11;
    var d = typeof Object.getOwnPropertyDescriptor === "function" ? Object.getOwnPropertyDescriptor(Array.prototype, "toLocaleString") : { writable: true, enumerable: false, configurable: true };
    var cases = [
        [[3], "3.00"], [[3.5], "3.50"], [[0], "0.00"], [[-0.5], "-0.50"], [[1234.567], "1,234.57"], [[99.0004], "99.00"], [[NaN], "NaN"], [[Infinity], "Infinity"],
        [[1e21], "1,000,000,000,000,000,000,000.00"], [[3.14159], "3.14"], [[1234.567, 3], "1,234.57, 3.00"], [[1, "a", true], "1.00, a, true"], [[], ""],
        [[null, undefined, true, "x"], ", , true, x"], [[1, [2, 3]], "1.00, 2.00, 3.00"], [[new Number(1), 2], legacy ? "1.00, 2.00" : "1, 2.00"]
    ];
    var good = 0, wrong = "", i, got, err, r, total, hole = [, , 1], text = "\nfunction toLocaleString() {\n    [native code]\n}\n";
    var like = { length: 2 }, withArgs = { toLocaleString: function (a, b, c) { return a + " " + b + " " + c; } };
    var oldString = String.prototype.toLocaleString, oldBoolean = Boolean.prototype.toLocaleString, oldNumber = Number.prototype.toLocaleString, oldObject = Object.prototype.toLocaleString;
    for (i = 0; i < cases.length; i++) {
        got = cases[i][0].toLocaleString();
        if (got === cases[i][1])
            good++;
        else
            wrong += " [" + cases[i][1] + " => " + got + "]";
    }
    ok(good === cases.length, "the parts of an array as Windows 11 joins them in " + good + " of " + cases.length + " cases:" + wrong);
    ok(hole.toLocaleString() === ", , 1.00", "a hole is empty: " + hole.toLocaleString().length + " characters, " + (hole.toLocaleString() === ", , 1.00"));
    ok([withArgs].toLocaleString("x", "y", "z") === "undefined undefined undefined", "an object is asked by its toLocaleString without the arguments: " + [withArgs].toLocaleString("x", "y", "z"));
    try {
        String.prototype.toLocaleString = function () { return "s"; };
        Boolean.prototype.toLocaleString = function () { return "b"; };
        Number.prototype.toLocaleString = function () { return "n"; };
        r = [[["a"], "a"], [["a", "b"], "a, b"], [[true], "true"], [[true, false], "true, false"], [[1, 2], "1.00, 2.00"]];
        good = 0;
        wrong = "";
        for (i = 0; i < r.length; i++)
            if (r[i][0].toLocaleString() === r[i][1])
                good++;
            else
                wrong += " [" + r[i][1] + " => " + r[i][0].toLocaleString() + "]";
        delete String.prototype.toLocaleString;
        if (["a"].toLocaleString() === "a")
            good++;
        else
            wrong += " [after the delete => " + ["a"].toLocaleString() + "]";
        Object.prototype.toLocaleString = function () { return "o"; };
        if ([{}].toLocaleString() === "o")
            good++;
        else
            wrong += " [a plain object => " + [{}].toLocaleString() + "]";
        ok(good === r.length + 2, "a primitive is written as it is, whatever the prototypes say, and an object is asked (" + good + " of " + (r.length + 2) + "):" + wrong);
    } finally {
        String.prototype.toLocaleString = oldString;
        Boolean.prototype.toLocaleString = oldBoolean;
        Number.prototype.toLocaleString = oldNumber;
        Object.prototype.toLocaleString = oldObject;
    }
    like[0] = { toLocaleString: function () { return "foo"; } };
    like[1] = { toLocaleString: function () { return "bar"; } };
    ok(call.call(n, like) === "foo, bar" && call.call(n, {}) === "" && call.call(n, "ab") === "a, b", "an array-like object, an empty one and a string: " + call.call(n, like) + " | " + call.call(n, {}) + " | " + call.call(n, "ab"));
    good = 0;
    total = 3;
    [undefined, null, external.nullDisp].forEach(function (self) {
        err = raises(function () { return call.call(n, self); });
        if (err !== null && err.name === "TypeError" && err.number === -2146823281)
            good++;
    });
    if (typeof Object.create === "function") {
        total++;
        err = raises(function () { return call.call(n, [Object.create(null)]); });
        good += err !== null && err.name === "TypeError" && err.number === -2146823286 ? 1 : 0;
    }
    ok(good === total, "undefined, null and nullDisp raise Object expected, an object without toLocaleString Function expected, in " + good + " of " + total + " cases");
    ok((mode < 7 || n.length === 0) && typeof n === "function" && d.writable === true && d.enumerable === false && d.configurable === true &&
       Object.prototype.hasOwnProperty.call(Array.prototype, "toLocaleString") && n !== Object.prototype.toLocaleString && n !== Number.prototype.toLocaleString,
       "toLocaleString is a member of Array.prototype: length " + n.length + ", writable " + d.writable + ", enumerable " + d.enumerable);
    ok("" + n === text && n.toString() === text && Function.prototype.toString.call(n) === text, "the text of the function is that of a native function");
}
