/*
 * PROJECT:     LiberNT HTML document
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     JS gate pin of three members of IE that lntweb had nowhere, as Wine's documentmode reads them
 *              from the mode 9 on: getAttributeNodeNS of an element, getSelection of a document and the
 *              internalSubset of a doctype
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
function run_tests() {
    try {
        checks();
    } catch (e) {
        ok(false, "exception: " + e);
    }
}

function own(object, name) {
    return Object.prototype.hasOwnProperty.call(object, name);
}

function checks() {
    var d = document.createElement("div"), a, r;
    d.setAttribute("ID", "x");
    d.setAttribute("data-x", "1");
    ok(own(Element.prototype, "getAttributeNodeNS"), "getAttributeNodeNS is a member of Element.prototype");
    a = d.getAttributeNodeNS(null, "ID");
    ok(a && a.value === "x" && a === d.getAttributeNode("ID"), "the attribute by the null namespace and its local name: " + a);
    ok(d.getAttributeNodeNS(null, "id") === null, "the local name is read as written");
    ok(d.getAttributeNodeNS("", "ID") === null, "an empty namespace is not the null namespace");
    ok(d.getAttributeNodeNS("http://www.w3.org/1999/xhtml", "ID") === null, "an attribute without a namespace is not in a namespace");
    ok(d.getAttributeNodeNS(undefined, "data-x") === d.getAttributeNode("data-x") && d.getAttributeNodeNS(null, "none") === null,
       "no namespace given is the null namespace, and a missing attribute is null");
    ok(own(Document.prototype, "getSelection") && typeof document.getSelection === "function", "getSelection is a member of Document.prototype");
    r = document.getSelection();
    ok(r && typeof r === "object" && r === window.getSelection() && r === document.getSelection(),
       "getSelection of the document answers the selection of the window: " + r);
    ok(own(DocumentType.prototype, "internalSubset"), "internalSubset is a member of DocumentType.prototype");
    ok(document.doctype.internalSubset === null, "the doctype of an HTML document has no internal subset: " + document.doctype.internalSubset);
}
