/*
 * PROJECT:     LiberNT HTML document
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     JS gate pin of three methods of HTMLElement as measured on Windows 11 on 2026-12-13: clearAttributes
 *              keeps the id alone, getAdjacentText reads the text next to an element, and replaceAdjacentText
 *              answers the old text and replaces it whole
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
    var d = document.createElement("div"), span, r, e = document.createElement("i");
    e.innerHTML = "<u></u>";
    d.innerHTML = "<p>A<span id=\"s\">B<b>x</b>C</span>D</p>";
    document.body.appendChild(d);
    span = d.getElementsByTagName("span")[0];
    ok(own(HTMLElement.prototype, "clearAttributes") && own(HTMLElement.prototype, "getAdjacentText")
       && own(HTMLElement.prototype, "replaceAdjacentText"), "clearAttributes, getAdjacentText and replaceAdjacentText are members of HTMLElement.prototype");
    r = [span.getAdjacentText("beforeBegin"), span.getAdjacentText("afterBegin"), span.getAdjacentText("beforeEnd"), span.getAdjacentText("afterEnd")].join("|");
    ok(r === "A|B|C|D", "the adjacent text of the four positions: " + r);
    ok(e.getAdjacentText("afterEnd") === "" && e.getAdjacentText("beforeEnd") === "" && e.firstChild.getAdjacentText("beforeBegin") === "",
       "no adjacent text is \"\"");
    r = span.replaceAdjacentText("afterEnd", "N");
    ok(r === "D" && span.getAdjacentText("afterEnd") === "N" && d.innerHTML === "<p>A<span id=\"s\">B<b>x</b>C</span>N</p>", "afterEnd answers the old text and is replaced: " + r + " " + d.innerHTML);
    r = span.replaceAdjacentText("afterBegin", "M");
    ok(r === "B" && span.innerHTML === "M<b>x</b>C", "afterBegin is replaced: " + r + " " + span.innerHTML);
    r = span.replaceAdjacentText("beforeEnd", "");
    ok(r === "C" && span.innerHTML === "M<b>x</b>", "an empty text removes the adjacent text: " + r + " " + span.innerHTML);
    r = span.replaceAdjacentText("beforeBegin", "Z");
    ok(r === "A" && d.innerHTML === "<p>Z<span id=\"s\">M<b>x</b></span>N</p>", "beforeBegin is replaced: " + r + " " + d.innerHTML);
    d.setAttribute("id", "keep");
    d.setAttribute("title", "t");
    d.setAttribute("class", "c");
    d.clearAttributes();
    r = [d.getAttribute("id"), d.hasAttribute("title"), d.hasAttribute("class"), d.attributes.length].join("|");
    ok(r === "keep|false|false|1", "clearAttributes keeps the id alone: " + r);
}
