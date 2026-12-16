/*
 * PROJECT:     LiberNT HTML document
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The value of an attribute is its text node from mode 9 on
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
function run_tests() {
    var e = document.createElement("div"), a, modern = document.documentMode >= 9, text;

    e.setAttribute("test", "wine");
    a = e.getAttributeNode("test");
    ok(__lntBridge(a, "IHTMLDOMAttribute2", "hasChildNodes", 0, []) === modern, "the host sees the wrong children");
    text = __lntBridge(a, "IHTMLDOMAttribute2", "firstChild", 1, []);
    ok(modern ? text.nodeType === 3 && text.data === "wine" : text === null, "firstChild of the host = " + text);
    if (!modern)
        return;
    ok(a.hasChildNodes() === true, "no children");
    ok(a.childNodes.length === 1 && a.childNodes[0] === a.firstChild && a.lastChild === a.firstChild, "the children differ");
    text = a.firstChild;
    e.setAttribute("test", "new");
    ok(a.firstChild === text && text.data === "new", "the text is " + a.firstChild.data);
    a.value = "";
    ok(!a.hasChildNodes() && a.childNodes.length === 0 && a.firstChild === null, "an empty attribute has children");
    ok(!e.hasChildNodes() && e.firstChild === null && e.childNodes.length === 0, "the element has children");
}
