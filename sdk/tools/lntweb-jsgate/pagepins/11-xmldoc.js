/*
 * PROJECT:     LiberNT HTML document
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     JS gate pin of the documents DOMParser makes for XML types: the display name of the MIME type
 *              for any spelling of the type, and no anchors (DocumentXmlMime, as on Windows 11)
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
    var parser = new DOMParser(), text = "<a name=\"test\">wine</a>";
    var types = ["text/xmL", "aPPlication/xml", "application/xhtml+xml", "image/svg+xml"];
    var names = ["XML Document", "XML Document", "XHTML Document", "SVG Document"];
    for (var i = 0; i < types.length; i++) {
        var doc = parser.parseFromString(text, types[i]);
        ok(doc.mimeType === names[i], types[i] + " gives the mimeType " + doc.mimeType + ", expected " + names[i]);
        ok(String(doc) === "[object XMLDocument]", types[i] + " gives " + doc);
    }
    var xml = parser.parseFromString(text, "text/xml");
    ok(xml.anchors.length === 0, "an XML document has " + xml.anchors.length + " anchors");
    ok(xml.querySelector("a") !== null, "the XML document lost its element");
    var html = parser.parseFromString("<a name=\"test\">wine</a>", "text/html");
    ok(html.anchors.length === 1, "an HTML document has " + html.anchors.length + " anchors");
}
