/*
 * PROJECT:     LiberNT HTML document
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     a whole page given to DOMParser or made by createHTMLDocument has one html, head and body element, not a page inside the body of another
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
function run_tests() {
    function check(doc, what) {
        ok(doc.getElementsByTagName("html").length === 1, what + ": html elements = " + doc.getElementsByTagName("html").length);
        ok(doc.getElementsByTagName("head").length === 1, what + ": head elements = " + doc.getElementsByTagName("head").length);
        ok(doc.getElementsByTagName("body").length === 1, what + ": body elements = " + doc.getElementsByTagName("body").length);
        ok(doc.documentElement.tagName === "HTML", what + ": documentElement = " + doc.documentElement.tagName);
    }
    function parse(text) {
        return new DOMParser().parseFromString(text, "text/html");
    }
    var doc = document.implementation.createHTMLDocument("name");

    check(doc, "createHTMLDocument");
    ok(doc.title === "name", "title = " + doc.title);
    ok(doc.body.childNodes.length === 0, "the body of a new document has " + doc.body.childNodes.length + " nodes");

    doc = parse("<!DOCTYPE html><html><head><title>a</title></head><body id='b'><p>text</p></body></html>");
    check(doc, "page");
    ok(doc.body.id === "b", "body id = " + doc.body.id);
    ok(doc.title === "a", "title of the page = " + doc.title);

    doc = parse("<body id='c'><p>text</p></body>");
    check(doc, "body");
    ok(doc.body.id === "c", "body id = " + doc.body.id);

    doc = parse("<p>text</p><!-- <html> -->");
    check(doc, "fragment");
    ok(doc.body.firstChild.tagName === "P", "first child = " + doc.body.firstChild.tagName);
}
