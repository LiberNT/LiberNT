/*
 * PROJECT:     LiberNT HTML document
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     JS gate pin: in the mode 9 an element has neither spellcheck nor classList (Wine's documentmode
 *              elem_props); they come with the mode 10
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
function run_tests() {
    try {
        checks();
    } catch (e) {
        ok(false, "exception: " + e);
    }
}

function checks() {
    var d = document.createElement("div");
    ok(document.documentMode === 9, "the page is in the mode 9: " + document.documentMode);
    ok(!("spellcheck" in document.documentElement), "spellcheck is not found in the document element in the mode 9");
    ok(!("classList" in document.createElement("style")), "classList is not found in a style element in the mode 9");
    ok(!("classList" in document.body) && !("spellcheck" in document.body), "nor is either found in the body");
    d.className = "a b";
    ok(d.className === "a b" && d.getAttribute("class") === "a b", "className still works in the mode 9: " + d.className);
}
