/*
 * PROJECT:     LiberNT HTML document
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     JS gate pin of DOMParser called without new in document mode 11 (Wine's es5 DOMParser): it
 *              makes a parser as new does, each call another one, and it parses as before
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
    var p;
    ok(document.documentMode === 11, "the document mode is " + document.documentMode);
    p = DOMParser();
    ok(Object.getPrototypeOf(p) === DOMParser.prototype, "the prototype of a parser made without new is " + Object.getPrototypeOf(p));
    ok(p !== new DOMParser() && new DOMParser() !== new DOMParser(), "two parsers are the same object");
    ok(p instanceof DOMParser, "a parser made without new is not an instance of DOMParser");
    ok(p.parseFromString("<a name=\"test\">wine</a>", "text/html").anchors.length === 1, "a parser made without new does not parse");
    var text = { toString: function () { return "<a name=\"test\">wine</a>"; } }, xml = p.parseFromString(text, "text/xml");
    ok(xml.childNodes.length === 1 && xml.childNodes[0].nodeName === "a", "the text of an XML document from an object with a toString gives " + xml.childNodes.length + " children");
    ok(p.parseFromString(text, "text/html").anchors.length === 1, "the text of an HTML document from an object with a toString gives " + p.parseFromString(text, "text/html").anchors.length + " anchors");
    ok(xml.mimeType === "XML Document" && p.parseFromString(text, "aPPlication/xml").mimeType === "XML Document" &&
       p.parseFromString(text, "application/xhtml+xml").mimeType === "XHTML Document" && p.parseFromString(text, "image/svg+xml").mimeType === "SVG Document",
       "the mimeType of an XML document is the display name of its type for any spelling: " + xml.mimeType);
    ok(p.parseFromString(text, "text/hTml").anchors.length === 1, "text/hTml in mixed case gives " + p.parseFromString(text, "text/hTml").anchors.length + " anchors");
    var html = p.parseFromString(text, "text/html"), top = html.childNodes[html.childNodes.length - 1], anchor = html.anchors[0];
    ok((html.childNodes.length === 1 || html.childNodes.length === 2) && top.nodeName === "HTML" && top.nodeValue === null, "the last child of an HTML document is the html element: " + top.nodeName);
    ok(anchor !== undefined && anchor.nodeName === "A" && anchor.nodeValue === null, "the anchor of an HTML document is " + anchor);
    ok(anchor && anchor.parentNode.nodeName === "BODY" && anchor.parentNode.nodeValue === null && anchor.parentNode.parentNode === top, "the anchor sits in the body, the body in the html element: " + (anchor && anchor.parentNode.nodeName));
    ok(DOMParser.length === 0 && "" + DOMParser === "\nfunction DOMParser() {\n    [native code]\n}\n", "DOMParser prints " + ("" + DOMParser));
    var bad = ["application/html", "wine/test+xml", "image/jpeg", "text/plain", "text/xsl", "text/xml; charset=utf-8", "html", "+xml", "xml", 42, null, undefined, ""], e, i, err, one;
    for (i = 0; i < bad.length; i++) {
        err = null;
        try {
            p.parseFromString("<a/>", bad[i]);
        } catch (ex) {
            err = ex;
        }
        ok(err !== null && err.name === "Error" && err.number === -2147024809 && err.message === "Invalid argument." && err instanceof Error && !(err instanceof DOMException) && "" + err === "Error: Invalid argument.",
           "parseFromString with mime type " + bad[i] + " raises " + (err && "" + err));
    }
    err = null;
    try {
        p.parseFromString("<a/>");
    } catch (ex) {
        err = ex;
    }
    ok(err !== null && err.name === "TypeError" && err.message === "Argument not optional" && err.number === -2147418113, "parseFromString without a mime type raises " + (err && "" + err));
    err = null;
    try {
        DOMParser.prototype.parseFromString.call({}, "<a/>", "text/xml");
    } catch (ex) {
        err = ex;
    }
    ok(err !== null && err.name === "TypeError" && err.message === "Invalid calling object" && err.number === -2147418113, "parseFromString on another object raises " + (err && "" + err));
    ["text/xml", "application/xml", "image/svg+xml"].forEach(function (type) {
        var x = p.parseFromString("<a name=\"test\">wine</a>", type), node = document.importNode(x.childNodes[0], true);
        ok(x.childNodes[0].nodeName === "a" && node.nodeName === "a" && node.nodeValue === null && node.firstChild.nodeValue === "wine",
           "a node imported from a " + type + " document keeps its name: " + node.nodeName);
    });
    var malformed = ["<invalid>xml", "<a><b></a>", "<a>&", "   ", "plain text", "<a/><b/>", "<a x=\"1\" x=\"2\"/>", "<a/>junk"], good = 0;
    for (i = 0; i < malformed.length; i++) {
        err = null;
        try {
            p.parseFromString(malformed[i], i % 2 ? "TEXT/XML" : "text/xml");
        } catch (ex) {
            err = ex;
        }
        if (err !== null && err.name === "SyntaxError" && err.message === "SyntaxError" && err.number === undefined &&
            err instanceof DOMException && !(err instanceof Error) && !(err instanceof SyntaxError) && "" + err === "SyntaxError")
            good++;
    }
    ok(good === malformed.length, "XML that is not well formed raises a DOMException named SyntaxError in " + good + " of " + malformed.length + " texts");
    one = p.parseFromString("", "text/xml");
    ok(one.childNodes.length === 0 && one.documentElement === null, "an empty text gives a document with " + one.childNodes.length + " children");
    var full = "<?xml version=\"1.0\" encoding=\"UTF-8\"?><!DOCTYPE a [ <!ELEMENT a EMPTY> ]><!-- a comment --><a x=\"1\"><![CDATA[ < > & ]]>text&amp;<?pi data?><b/></a>";
    one = p.parseFromString(full, "text/xml");
    ok(one.getElementsByTagName("b").length === 1 && one.readyState === "complete" && one.documentElement.namespaceURI === null &&
       one.getElementsByTagName("b")[0].namespaceURI === null && one.contentType === undefined && one.url === undefined,
       "a well formed document is complete and its elements have no namespace: " + one.readyState + ", " + one.documentElement.namespaceURI);
    ok(p.parseFromString("<a xmlns=\"urn:x\"><b/></a>", "text/xml").getElementsByTagName("b")[0].namespaceURI === "urn:x", "an element inherits the namespace its parent declares");
    ok(p.parseFromString("<parsererror></parsererror>", "text/xml").childNodes.length === 1, "a well formed document with a parsererror element parses");
    /* the order of the errors: the number of arguments, then the parser, then the values */
    var f = DOMParser.prototype.parseFromString;
    good = 0;
    try { p.parseFromString("<a/>"); } catch (e) { good += e instanceof TypeError && e.message === "Argument not optional" && e.number === -2147418113; }
    try { p.parseFromString(); } catch (e) { good += e instanceof TypeError && e.message === "Argument not optional" && e.number === -2147418113; }
    try { f.call({}, "<a/>"); } catch (e) { good += e instanceof TypeError && e.message === "Argument not optional" && e.number === -2147418113; }
    try { f.call({}, "<a/>", "text/xml"); } catch (e) { good += e instanceof TypeError && e.message === "Invalid calling object" && e.number === -2147418113; }
    try { f.call(undefined, "<a/>", "text/xml"); } catch (e) { good += e instanceof TypeError && e.message === "Invalid calling object" && e.number === -2147418113; }
    try { f.call(5, "junk", "bogus"); } catch (e) { good += e instanceof TypeError && e.message === "Invalid calling object" && e.number === -2147418113; }
    try { p.parseFromString("<a/>", null); } catch (e) { good += e instanceof Error && !(e instanceof TypeError) && e.message === "Invalid argument." && e.number === -2147024809; }
    ok(good === 7, "the errors come in the measured order in " + good + " of 7 cases");
    ok(f.call(p, "<a/>", "text/xml").documentElement.tagName === "a" && f.apply(p, ["<b/>", "text/xml"]).documentElement.tagName === "b" &&
       p.parseFromString("<c/>", "text/xml", "ignored").documentElement.tagName === "c" && typeof DOMParser() === "object",
       "the parser works through call and apply, a third argument is ignored, and the parser without new is an object");
}
