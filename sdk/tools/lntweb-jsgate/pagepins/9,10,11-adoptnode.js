/*
 * PROJECT:     LiberNT HTML document
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     document.adoptNode takes a node out of its tree and its document (DOM Level 3 Core), and the members of document.implementation are on its prototype (es5.js prototypes)
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
function run_tests() {
    var other = document.implementation.createHTMLDocument("other"), node = other.createElement("div"), code = 0, proto = DOMImplementation.prototype;

    node.innerHTML = "<b>text</b>";
    other.body.appendChild(node);
    ok(Document.prototype.hasOwnProperty("adoptNode"), "adoptNode is not on Document.prototype");
    ok(document.adoptNode(node) === node, "adoptNode returned another node");
    ok(node.parentNode === null, "the node kept its parent");
    ok(other.body.childNodes.length === 0, "the old document kept the node");
    ok(node.ownerDocument === document, "the node kept its document");
    ok(node.firstChild.firstChild.ownerDocument === document, "a text in the node kept its document");
    try {
        document.adoptNode(other);
    } catch (e) {
        code = e.code;
    }
    ok(code === 9, "adoptNode of a document threw " + code);

    ok(proto.hasOwnProperty("createHTMLDocument"), "createHTMLDocument is not on the prototype");
    ok(!document.implementation.hasOwnProperty("createHTMLDocument"), "createHTMLDocument is on the object");
    ok(String(proto) === "[object DOMImplementationPrototype]", "the prototype is " + proto);
    ok(String(document.implementation) === "[object DOMImplementation]", "the object is " + document.implementation);
}
