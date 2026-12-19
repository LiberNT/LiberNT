/*
 * PROJECT:     LiberNT HTML document
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     JS gate pin of the responseXML of a request, as Wine's xhr.js reads it: a host object without a
 *              prototype that owns its members in the mode 9, a document of the page named after its MIME type after
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
function run_tests() {
    try {
        checks();
    } catch (e) {
        ok(false, "exception: " + e);
    }
}

function answer(type) {
    __lnt.request = function () {
        return { status: 200, headers: "HTTP/1.1 200 OK\r\nContent-Type: " + type + "\r\n\r\n", body: "<?xml version=\"1.0\"?>\n<a name=\"test\">wine</a>" };
    };
    var external = __lnt.external;
    __lnt.external = function (op, handle, name) {
        if (document.documentMode >= 10 || (op !== 18 && handle !== 4711))
            return external.apply(null, arguments);
        return name === "createElement" ? 1 : 0;
    };
}

function read(type) {
    var xhr = new XMLHttpRequest();
    answer(type);
    xhr.open("GET", "http://winetest.example.org/a.xml", false);
    xhr.send();
    return xhr.responseXML;
}

function checks() {
    var v = document.documentMode, x = v < 10 ? __lntHost(4711) : read("text/xml"), r;
    r = Object.prototype.toString.call(x);
    ok(r === (v < 10 ? "[object Object]" : v < 11 ? "[object Document]" : "[object XMLDocument]"), "toString: " + r);
    r = Object.getPrototypeOf(x);
    if (v < 10) {
        answer("text/xml");
        ok(r === null, "prototype: " + r);
        ok(Object.prototype.hasOwnProperty.call(x, "createElement"), "createElement is not an own member");
        ok(!Object.prototype.hasOwnProperty.call(x, "anchors"), "anchors is an own member");
        ok(!("anchors" in x), "anchors is a member");
        return;
    }
    ok(r === (v < 11 ? window.Document.prototype : window.XMLDocument.prototype), "prototype: " + r);
    ok(!x.hasOwnProperty("createElement"), "createElement is an own member");
    ok("anchors" in x && x.anchors.length === 0, "anchors: " + x.anchors);
    r = read("text/xml").mimeType;
    ok(r === "XML Document", "mimeType of text/xml: " + r);
    r = read("application/xHtml+xml").mimeType;
    ok(r === "XHTML Document", "mimeType of application/xhtml+xml: " + r);
    r = read("image/SvG+xml").mimeType;
    ok(r === "SVG Document", "mimeType of image/svg+xml: " + r);
    r = read("Wine/Test+xml").mimeType;
    ok(r === "XML Document", "mimeType of Wine/Test+xml: " + r);
}
