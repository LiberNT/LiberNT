/*
 * PROJECT:     LiberNT HTML document
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     JS gate pin of IHTMLElement2::getClientRects through the bridge: a collection with a length
 *              and item(), every rect carrying top, left, right, bottom, width and height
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
    var span = document.createElement("span");
    span.innerHTML = "some text in a line";
    document.body.appendChild(span);
    var native = span.getClientRects();
    var rects = __lntBridge(span, "IHTMLElement2", "getClientRects", 0, []);
    ok(typeof rects.length === "number", "collection length is " + typeof rects.length);
    ok(typeof rects.item === "function", "collection item is " + typeof rects.item);
    ok(rects.length === native.length, "collection has " + rects.length + " rects, the element " + native.length);
    for (var i = 0; i < rects.length; i++) {
        var r = rects.item(i), n = native.item ? native.item(i) : native[i];
        ok(r.left === n.left && r.top === n.top && r.right === n.right && r.bottom === n.bottom,
           "rect " + i + " is " + [r.left, r.top, r.right, r.bottom].join(",") + ", the element " + [n.left, n.top, n.right, n.bottom].join(","));
        ok(r.width === r.right - r.left && r.height === r.bottom - r.top, "rect " + i + " size " + r.width + "x" + r.height);
    }
}
