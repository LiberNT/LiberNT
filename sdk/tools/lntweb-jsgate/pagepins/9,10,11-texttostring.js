/*
 * PROJECT:     LiberNT HTML document
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     JS gate pin: Text.prototype owns no toString (Wine's documentmode prototype props); a text node
 *              answers its tag outside a serialization and is serialized as its data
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
    var own = function (o, k) { return Object.prototype.hasOwnProperty.call(o, k); };
    var t = document.createTextNode("abc"), d = document.createElement("div"), r;
    ok(own(Text.prototype, "splitText") && !own(Text.prototype, "toString"), "Text.prototype owns splitText and no toString");
    ok(typeof Text.prototype.toString === "function" && Object.prototype.toString.call(t) === "[object Text]",
       "a text node answers its tag: " + Object.prototype.toString.call(t));
    r = String(t);
    ok(r === "[object Text]", "String of a text node is its tag: " + r);
    d.appendChild(t);
    r = d.innerHTML;
    ok(r === "abc", "a text node is still serialized as its data: " + r);
    r = d.firstChild.data;
    ok(r === "abc", "data reads: " + r);
    r = document.body.appendChild(d).outerHTML;
    ok(r === "<div>abc</div>", "outerHTML of an element with a text: " + r);
}
