/*
 * PROJECT:     LiberNT HTML document
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The rules of a style element reach currentStyle: selector, weight, order, inheritance and media
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

function run_tests() {
    var style = document.createElement("style"), host = document.createElement("div");
    style.type = "text/css";
    document.getElementsByTagName("head")[0].appendChild(style);
    var css = "/* .a{color:lime} */ .a { color: red; margin: 3px } #one { color: blue } div.a { font-style: italic }\n" +
              "p, span.b { display: block; color: green !important }\n" +
              "@media print { .a { text-align: right } } @media screen { .a { visibility: hidden } }\n" +
              ".a { margin-left: 5px }";
    if (style.styleSheet)
        style.styleSheet.cssText = css;
    else
        style.appendChild(document.createTextNode(css));
    host.innerHTML = '<div id="one" class="a"><b id="in">x</b></div><div id="two" class="a" style="color: navy">' +
                     '<span id="s" class="b" style="color: navy">y</span></div><div id="three">z</div>';
    document.body.appendChild(host);
    var one = document.getElementById("one").currentStyle, two = document.getElementById("two").currentStyle;
    var s = document.getElementById("s").currentStyle, three = document.getElementById("three").currentStyle;
    ok(one.color === "blue", "the id selector: " + one.color);
    ok(two.color === "navy", "the style attribute: " + two.color);
    ok(s.color === "green", "an important rule: " + s.color);
    ok(s.display === "block", "display from a rule: " + s.display);
    ok(one.fontStyle === "italic", "div.a: " + one.fontStyle);
    ok(one.marginLeft === "5px", "the later rule: " + one.marginLeft);
    ok(one.marginTop === "3px", "a side of the shorthand: " + one.marginTop);
    ok(one.textAlign === "left", "a rule for print: " + one.textAlign);
    ok(one.visibility === "hidden", "a rule for screen: " + one.visibility);
    ok(document.getElementById("in").currentStyle.color === "blue", "the colour of the parent: " + document.getElementById("in").currentStyle.color);
    ok(document.getElementById("in").currentStyle.marginTop !== "3px", "the margin of the parent was inherited");
    ok(three.fontStyle === "normal", "an element no rule names: " + three.fontStyle);
    if (window.getComputedStyle) {
        var computed = window.getComputedStyle(document.getElementById("one"), null);
        ok(computed.color === "rgb(0, 0, 255)", "computed color = " + computed.color);
        ok(computed.getPropertyValue("margin-left") === "5px", "computed margin-left = " + computed.getPropertyValue("margin-left"));
        ok(computed.marginLeft === "5px", "computed marginLeft = " + computed.marginLeft);
    }
    style.parentNode.removeChild(style);
    ok(document.getElementById("one").currentStyle.fontStyle === "normal", "after the sheet left: " + document.getElementById("one").currentStyle.fontStyle);
}
