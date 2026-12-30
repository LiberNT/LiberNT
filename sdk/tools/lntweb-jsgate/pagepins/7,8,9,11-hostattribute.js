/*
 * PROJECT:     LiberNT HTML document
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     An attribute a host set keeps the type of its value until the page changes it
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
function run_tests() {
    var bridge = __lntBridge, e = document.createElement("div"), list, node, i, value;

    function nodeValue() {
        var length = bridge(list, "IHTMLAttributeCollection", "length", 1, []);

        for (i = 0; i < length; i++) {
            node = bridge(list, "IHTMLAttributeCollection", "item", 0, [i]);
            if (bridge(node, "IHTMLDOMAttribute", "nodeName", 1, []) === "test")
                return bridge(node, "IHTMLDOMAttribute", "nodeValue", 1, []);
        }
        return undefined;
    }

    document.body.appendChild(e);
    bridge(e, "IHTMLElement", "setAttribute", 0, ["test", 7, 0]);
    list = bridge(e, "IHTMLDOMNode", "attributes", 1, []);
    value = nodeValue();
    ok(value === 7, "nodeValue = " + typeof value + " " + value);
    e.setAttribute("test", "7a");
    value = nodeValue();
    ok(value === "7a", "nodeValue after setAttribute = " + typeof value + " " + value);
    value = bridge(e, "IHTMLElement", "getAttribute", 0, ["test", 0]);
    ok(value === "7a", "getAttribute after setAttribute = " + typeof value + " " + value);
    bridge(e, "IHTMLElement", "setAttribute", 0, ["test", "x", 0]);
    value = nodeValue();
    ok(value === "x", "nodeValue of the second host value = " + typeof value + " " + value);
}
