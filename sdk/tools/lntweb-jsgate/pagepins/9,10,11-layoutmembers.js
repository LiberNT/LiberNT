/*
 * PROJECT:     LiberNT HTML document
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A deleted layout member of Element is gone from every element, and a computed z-index is a number
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
function run_tests() {
    var names = ["clientWidth", "clientHeight", "scrollWidth", "scrollHeight", "scrollLeft", "scrollTop"], i, saved, div, style;

    for (i = 0; i < names.length; i++) {
        saved = Object.getOwnPropertyDescriptor(Element.prototype, names[i]);
        ok(!!saved, names[i] + " is not a member of Element.prototype");
        delete Element.prototype[names[i]];
        ok(!(names[i] in document.body), names[i] + " is still a member of the body");
        Object.defineProperty(Element.prototype, names[i], saved);
        ok(typeof document.body[names[i]] === "number", "body." + names[i] + " = " + typeof document.body[names[i]]);
    }
    div = document.createElement("div");
    document.body.appendChild(div);
    style = window.getComputedStyle(div, null);
    div.style.zIndex = 2;
    ok(style.zIndex === 2, "zIndex = " + style.zIndex + " " + typeof style.zIndex);
}
