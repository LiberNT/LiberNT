/*
 * PROJECT:     LiberNT HTML document
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A source set by the host loads the picture of an input once (events.c test_imgload)
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
function run_tests() {
    var tags = ["input", "img"], ifaces = ["IHTMLInputElement", "IHTMLImgElement"], i, j, el, calls, before;

    for (i = 0; i < tags.length; i++) {
        el = document.createElement(tags[i]);
        if (tags[i] === "input")
            el.setAttribute("type", "image");
        document.body.appendChild(el);
        calls = 0;
        el.onload = el.onerror = function () { calls++; };
        before = __timers.length;
        __lntBridge(el, ifaces[i], "src", 2, ["http://winetest.example.org/picture.png"]);
        ok(__timers.length === before + 1, tags[i] + ": loads started " + (__timers.length - before));
        for (j = before; j < __timers.length; j++)
            __lntFire(__timers[j]);
        ok(calls === 1, tags[i] + ": load or error events " + calls);
    }
}
