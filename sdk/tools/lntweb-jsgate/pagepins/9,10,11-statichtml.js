/*
 * PROJECT:     LiberNT HTML document
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     JS gate pin of toStaticHTML as documented: the dynamic elements and attributes leave the fragment
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
function run_tests() {
    var fragments = [
        ["<b>bold</b> text", "<b>bold</b> text"],
        ["a<script>x()</script>b", "ab"],
        ["a<SCRIPT src='x.js'></SCRIPT >b", "ab"],
        ["a<script>x()", "a"],
        ["<p onclick=\"x()\">t</p>", "<p>t</p>"],
        ["<p ONMOUSEOVER=x()>t</p>", "<p>t</p>"],
        ["<a href=\"javascript:x()\">t</a>", "<a>t</a>"],
        ["<a href=\" java\tscript:x()\">t</a>", "<a>t</a>"],
        ["<a href=\"vbscript:x()\">t</a>", "<a>t</a>"],
        ["<a href=\"&#106;avascript&colon;x()\">t</a>", "<a>t</a>"],
        ["<a href=\"page.html?a:b\">t</a>", "<a href=\"page.html?a:b\">t</a>"],
        ["<p title='\"<script>'>t</p>", "<p title=\"&quot;&lt;script&gt;\">t</p>"],
        ["<p style=\"width: expression(x())\">t</p>", "<p>t</p>"],
        ["<p style=\"color: red\">1 < 2</p>", "<p style=\"color: red\">1 &lt; 2</p>"],
        ["<!--[if IE]><script>x()</script><![endif]-->t", "t"],
        ["<scr<script>ipt>x()</script>", "ipt>x()"],
        ["<a href=\"http://example.org/\">t</a>", "<a href=\"http://example.org/\">t</a>"],
        ["<div><iframe src=\"javascript:x()\"></iframe>t</div>", "<div>t</div>"],
        ["<div><object data=\"x\"></object><embed src=\"x\">t</div>", "<div>t</div>"]
    ], i, made;

    for (i = 0; i < fragments.length; i++) {
        made = window.toStaticHTML(fragments[i][0]);
        ok(made === fragments[i][1], "toStaticHTML(" + fragments[i][0] + ") = " + made);
    }
    window.staticRan = false;
    window.toStaticHTML("<img src='x' onerror='window.staticRan = true'><script>window.staticRan = true</script>");
    ok(window.staticRan === false, "toStaticHTML ran a script of its fragment");
}
