/*
 * PROJECT:     LiberNT HTML document
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A document fragment is cloned with its children, as jQuery and other libraries do (DOM Level 3 Core, cloneNode)
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
function run_tests() {
    var fragment = document.createDocumentFragment(), copy, flat, error = null;

    fragment.appendChild(document.createElement("b")).appendChild(document.createTextNode("one"));
    fragment.appendChild(document.createElement("i"));
    try {
        copy = fragment.cloneNode(true).cloneNode(true);
        flat = fragment.cloneNode(false);
    } catch (e) {
        error = e;
    }
    ok(error === null, "cloneNode threw " + (error && error.message));
    if (error)
        return;
    ok(copy.nodeType === 11 && copy !== fragment, "the copy has the type " + copy.nodeType);
    ok(copy.childNodes.length === 2, "the copy has " + copy.childNodes.length + " children");
    ok(copy.firstChild.tagName === "B" && copy.firstChild.firstChild.data === "one" && copy.lastChild.tagName === "I", "the children of the copy");
    ok(copy.firstChild !== fragment.firstChild && fragment.childNodes.length === 2, "the fragment keeps its children");
    ok(flat.childNodes.length === 0, "a flat copy has " + flat.childNodes.length + " children");
}
