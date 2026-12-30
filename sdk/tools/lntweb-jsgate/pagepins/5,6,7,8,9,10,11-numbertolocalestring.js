/*
 * PROJECT:     LiberNT HTML document
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     JS gate pin of Number.prototype.toLocaleString as Windows 11 gives it, in the document modes 5 to
 *              11: the shortest decimal form rounded half up to two decimals in the modes before 11 and to three
 *              at most in the mode 11, with the thousands separator; and the object must be a Number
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
    var legacy = (document.documentMode || 8) < 11, n = Number.prototype.toLocaleString;
    var d = typeof Object.getOwnPropertyDescriptor === "function" ? Object.getOwnPropertyDescriptor(Number.prototype, "toLocaleString") : { writable: true, enumerable: false, configurable: true };
    var values = [3, 3.5, 0, -0.5, 1234.567, 99.0004, NaN, Infinity, -Infinity, 1e21, 3.14159, 1234.5, -1234.5, 1000, 1000000, 0.5, 1.005, 123456789.123, 999.995, 12, 0.125, 1234567.891, 1e-7];
    var oldText = ["3.00", "3.50", "0.00", "-0.50", "1,234.57", "99.00", "NaN", "Infinity", "-Infinity", "1,000,000,000,000,000,000,000.00", "3.14", "1,234.50", "-1,234.50", "1,000.00", "1,000,000.00", "0.50", "1.01", "123,456,789.12", "1,000.00", "12.00", "0.13", "1,234,567.89", "0.00"];
    var newText = ["3", "3.5", "0", "-0.5", "1,234.567", "99", "NaN", "\u221e", "-\u221e", "1,000,000,000,000,000,000,000", "3.142", "1,234.5", "-1,234.5", "1,000", "1,000,000", "0.5", "1.005", "123,456,789.123", "999.995", "12", "0.125", "1,234,567.891", "0"];
    var want = legacy ? oldText : newText, good = 0, wrong = "", i, got, err, number = legacy ? -2146823287 : -2146823172, refused = 0;
    var text = "\nfunction toLocaleString() {\n    [native code]\n}\n";
    for (i = 0; i < values.length; i++) {
        got = n.call(values[i]);
        if (got === want[i])
            good++;
        else
            wrong += " [" + values[i] + " => " + got + "]";
    }
    ok(good === values.length, "the text of a number as Windows 11 gives it in " + good + " of " + values.length + " cases:" + wrong);
    ok(n.call(new Number(5)) === (legacy ? "5.00" : "5"), "a Number object: " + n.call(new Number(5)));
    [["50"], ["abc"], [undefined], [null], [true], [{}], [[]], []].forEach(function (args) {
        err = raises(function () { return n.apply(Number.prototype, args); });
        if (err !== null && err.name === "TypeError" && err.message === "Number.prototype.toLocaleString: 'this' is not a Number object" && err.number === number)
            refused++;
    });
    ok(refused === 8, "another object is refused with the measured error in " + refused + " of 8 cases");
    ok(n.length === 0 && typeof n === "function" && d.writable === true && d.enumerable === false && d.configurable === true &&
       Object.prototype.hasOwnProperty.call(Number.prototype, "toLocaleString") && n !== Object.prototype.toLocaleString,
       "toLocaleString is a member of Number.prototype: length " + n.length + ", writable " + d.writable + ", enumerable " + d.enumerable);
    ok("" + n === text && n.toString() === text && Function.prototype.toString.call(n) === text,
       "the text of the function is that of a native function: " + Function.prototype.toString.call(n).length + " characters, " + ("" + n === text) + ", " + (n.toString() === text));
}
