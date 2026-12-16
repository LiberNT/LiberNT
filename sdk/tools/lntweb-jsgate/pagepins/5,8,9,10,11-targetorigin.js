/*
 * PROJECT:     LiberNT HTML document
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     postMessage takes a target origin with a host only, and / as the page itself from mode 9 on (documentmode.js postMessage targetOrigin)
 * COPYRIGHT:   Copyright 2016 Jacek Caban for CodeWeavers (the checks taken from Wine's mshtml tests)
 *              Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
function run_tests() {
    var mode = document.documentMode, seen = {}, i, code;
    var targets = [
        ["about:blank", 0, 0], ["file:///c:/x", 0, 0], ["file://winetest.example.org/x", 1, 0], ["mailto:a@winetest.example.org", 0, 0],
        ["javascript:void(0)", 0, 0], ["foo:bar", 0, 0], ["foo://winetest.example.org", 1, 0], ["http:", 0, 0], ["http://", 1, 0],
        ["http:winetest.example.org", 0, 0], ["http:/winetest.example.org", 0, 0], ["HTTP://WINETEST.EXAMPLE.ORG", 1, 1],
        ["http://winetest.example.org:80", 1, 1], ["http://winetest.example.org:81", 1, mode < 9 ? 1 : 0], ["https://winetest.example.org", 1, 0],
        ["/", mode >= 9 ? 1 : 0, mode >= 9 ? 1 : 0], ["//winetest.example.org", 0, 0], [" http://winetest.example.org", 1, 1],
        ["http://*", 1, 0], [" *", 0, 0], ["http://[::1]", 1, 0], ["\\\\winetest.example.org\\x", 0, 0]
    ];

    window.onmessage = function (e) {
        seen[mode < 9 ? window.event.data : e.data] = true;
    };
    for (i = 0; i < targets.length; i++) {
        code = null;
        try {
            window.postMessage(String(i), targets[i][0]);
        } catch (e) {
            code = mode < 10 ? e.number >>> 0 : e.code;
        }
        ok(code === (targets[i][1] ? null : mode < 10 ? 0x80070057 : 12), "'" + targets[i][0] + "' threw " + code);
    }
    while (__timers.length)
        __lntFire(__timers.shift());
    for (i = 0; i < targets.length; i++)
        ok(!!seen[i] === !!targets[i][2], "'" + targets[i][0] + "' delivered " + !!seen[i]);
}
