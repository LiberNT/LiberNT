/*
 * PROJECT:     LiberNT HTML document
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     an element with a name that no HTML version has is an HTMLUnknownElement (documentmode.js prototypes)
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
function run_tests() {
    ok(Object.getPrototypeOf(document.createElement("test")) === HTMLUnknownElement.prototype, "a made element is " + document.createElement("test"));
    document.body.innerHTML = "<other>text</other><section></section>";
    ok(Object.getPrototypeOf(document.body.firstChild) === HTMLUnknownElement.prototype, "a parsed element is " + document.body.firstChild);
    ok(Object.getPrototypeOf(document.body.lastChild) === HTMLElement.prototype, "a section is " + document.body.lastChild);
    ok(Object.getPrototypeOf(HTMLUnknownElement.prototype) === HTMLElement.prototype, "HTMLUnknownElement.prototype does not lead to HTMLElement.prototype");
}
