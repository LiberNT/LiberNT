/*
 * PROJECT:     LiberNT functional regression tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Exercise JScript sorting, arrays, regular expressions and arithmetic
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */
function check(ok) {
    if (!ok) WScript.Quit(1);
}
function sum(values) {
    var total = 0;
    for (var j = 0; j < values.length; ++j) total += values[j];
    return total;
}
var values = [];
for (var i = 100; i > 0; --i) values.push(i);
values.sort(function (a, b) { return a - b; });
check(values.length === 100);
check(values.slice(8, 12).join(",") === "9,10,11,12");
var total = sum(values);
check(total === 5050);
check(/^50[0-9]0$/.test(String(total)));
WScript.Echo("JS PASS " + total);
