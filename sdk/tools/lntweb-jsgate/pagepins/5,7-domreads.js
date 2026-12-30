/*
 * PROJECT:     LiberNT HTML document
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Members the COM interfaces read below mode 8, as Wine's dom.c reads them: class, tabIndex, action, dir, scroll, expando attributes, a comment and framesets
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

var B = __lntBridge;

function value(v) {
    return v !== null && typeof v === "object" && "__lntVt" in v ? v.v : v;
}

function read(object, iface, name) {
    return value(B(object, iface, name, 1, []));
}

function run_tests() {
    var body = document.body, select, input, form, comment, div, attr, frames, nodes, i;

    body.innerHTML = '<select id="s"></select><input id="i" class="testclass"><form id="f"></form><!--testing--><div id="d">x</div>';
    select = document.getElementById("s");
    input = document.getElementById("i");
    form = document.getElementById("f");
    div = document.getElementById("d");
    nodes = body.childNodes;
    for (i = 0; i < nodes.length; i++)
        if (nodes[i].nodeType === 8)
            comment = nodes[i];

    ok(read(select, "IHTMLElement2", "tabIndex") === 0, "tabIndex = " + read(select, "IHTMLElement2", "tabIndex"));
    ok(read(input, "IHTMLElement", "className") === "testclass", "className = " + read(input, "IHTMLElement", "className"));
    ok(read(form, "IHTMLFormElement", "action") === null, "action = " + read(form, "IHTMLFormElement", "action"));
    ok(read(comment, "IHTMLElement", "outerHTML") === "<!--testing-->", "outerHTML = " + read(comment, "IHTMLElement", "outerHTML"));
    ok(read(body, "IHTMLElement2", "dir") === null, "dir = " + read(body, "IHTMLElement2", "dir"));
    ok(read(body, "IHTMLElement2", "scrollTop") === 0, "scrollTop = " + read(body, "IHTMLElement2", "scrollTop"));
    ok(read(body, "IHTMLTextContainer", "scrollLeft") === 0, "scrollLeft = " + read(body, "IHTMLTextContainer", "scrollLeft"));

    ok(read(body, "IHTMLBodyElement", "scroll") === null, "scroll = " + read(body, "IHTMLBodyElement", "scroll"));
    B(body, "IHTMLBodyElement", "scroll", 2, ["no"]);
    ok(read(body, "IHTMLBodyElement", "scroll") === "no", "scroll after no = " + read(body, "IHTMLBodyElement", "scroll"));

    attr = B(document, "IHTMLDocument5", "createAttribute", 0, ["Test"]);
    B(div, "IHTMLElement4", "setAttributeNode", 0, [attr]);
    ok(read(attr, "IHTMLDOMAttribute2", "expando") === true, "expando = " + read(attr, "IHTMLDOMAttribute2", "expando"));
    B(attr, "IHTMLDOMAttribute", "nodeValue", 2, ["testing"]);
    ok(value(B(div, "IHTMLElement", "getAttribute", 0, ["Test", 0])) === "testing", "Test = " + value(B(div, "IHTMLElement", "getAttribute", 0, ["Test", 0])));
    B(div, "IHTMLElement", "setAttribute", 0, ["number", 1234, 0]);
    attr = B(div, "IHTMLElement4", "getAttributeNode", 0, ["number"]);
    ok(read(attr, "IHTMLDOMAttribute", "nodeValue") === 1234, "a number is kept: " + typeof read(attr, "IHTMLDOMAttribute", "nodeValue"));

    frames = document.createElement("frameset");
    B(frames, "IHTMLFrameSetElement", "rows", 2, ["25,*"]);
    ok(read(frames, "IHTMLFrameSetElement", "rows") === "25,*", "rows = " + read(frames, "IHTMLFrameSetElement", "rows"));
    frames.rows = "1,2";
    ok(frames.rows === "1,2", "rows of the page = " + frames.rows);

    ok(B(document, "IHTMLDocument2", "execCommand", 0, ["respectvisibilityindesign", false, true]) === true, "respectvisibilityindesign was refused");
    ok(read(navigator, "IOmNavigator", "cpuClass") === "x64", "cpuClass = " + read(navigator, "IOmNavigator", "cpuClass"));
    ok(read(navigator, "IOmNavigator", "onLine") === true, "onLine = " + read(navigator, "IOmNavigator", "onLine"));
    ok(screen.colorDepth === 32 && screen.availHeight === 560, "screen " + screen.colorDepth + " " + screen.availHeight);
}
