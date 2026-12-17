/*
 * PROJECT:     LiberNT HTML document
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A handler gets its event as an argument from mode 9 on, and through window.event before (documentmode.js storage events, message event)
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
function run_tests() {
    var legacy = document.documentMode < 9, calls = 0, e;

    function check() {
        calls++;
        ok(arguments.length === (legacy ? 0 : 1), "the handler got " + arguments.length + " arguments");
        ok(window.event && window.event.type === "click", "window.event = " + window.event);
        ok(legacy || arguments[0].type === "click", "the argument is no event");
    }

    document.body.innerHTML = "<div id='inline' onclick='window.inlineType = event.type'></div>";
    e = document.createElement("div");
    document.body.appendChild(e);
    e.onclick = check;
    e.click();
    ok(calls === 1, "the handler ran " + calls + " times");
    document.getElementById("inline").click();
    ok(window.inlineType === "click", "the event of the attribute handler has the type " + window.inlineType);
}
