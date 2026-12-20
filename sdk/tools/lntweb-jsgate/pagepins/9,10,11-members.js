/*
 * PROJECT:     LiberNT HTML document
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     JS gate pin of members Wine's documentmode reads from the mode 9 on (domimpl_props, doctype,
 *              window_props, elem_props): DOMImplementation has createDocument and createDocumentType, the
 *              document type has its name, the window has getSelection, and from the mode 10 an element has the
 *              pointer capture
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
    var v = document.documentMode, div = document.createElement("div"), impl = document.implementation, t, x, s;
    ok("getSelection" in window && typeof window.getSelection === "function", "the window has getSelection: " + typeof window.getSelection);
    s = window.getSelection();
    ok(typeof s === "object" && s !== null && s.rangeCount === 0 && String(s) === "", "an empty selection: " + s);
    ok(typeof impl.createDocumentType === "function" && typeof impl.createDocument === "function" && typeof impl.createHTMLDocument === "function" &&
       typeof impl.hasFeature === "function", "DOMImplementation has createDocument and createDocumentType");
    t = impl.createDocumentType("html", "-//W3C//DTD HTML 4.01//EN", "http://www.w3.org/TR/html4/strict.dtd");
    ok(t !== null && typeof t === "object" && t.name === "html" && typeof t.nodeType === "number", "a document type made by the implementation: " + t);
    x = impl.createDocument("", "root", null);
    ok(x !== null && typeof x === "object" && typeof x.documentElement === "object", "a document made by the implementation: " + x);
    ok(document.doctype !== null && document.doctype.name === "html" && document.doctype.publicId === "" && document.doctype.systemId === "",
       "the document type of the page has its name: " + document.doctype.name);
    ok((v >= 10) === ("msSetPointerCapture" in div) && (v >= 10) === ("msReleasePointerCapture" in div) && typeof div.msSetPointerCapture === (v >= 10 ? "function" : "undefined"),
       "pointer capture from the mode 10: " + typeof div.msSetPointerCapture);
}
