/*
 * PROJECT:     LiberNT HTML document
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     below mode 10 the target origin of postMessage is a string, not an object that has toString (documentmode.js postMessage)
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
function run_tests() {
    var code = 0;

    window.onmessage = function () {
        ok(false, "a message with an object as its target was delivered");
    };
    try {
        window.postMessage("x", { toString: function () { return "http://winetest.example.org"; } });
    } catch (e) {
        code = e.number >>> 0;
    }
    ok(code === 0x80070057, "an object as the target threw " + code);
    while (__timers.length)
        __lntFire(__timers.shift());
}
