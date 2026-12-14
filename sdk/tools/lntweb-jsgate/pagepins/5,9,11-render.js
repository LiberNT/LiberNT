/*
 * PROJECT:     LiberNT HTML document
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     JS gate pin of __lntRenderCheck: a change of the document is seen once, reads are not changes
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
    ok(typeof __lntRenderCheck === "function", "__lntRenderCheck is " + typeof __lntRenderCheck);
    if (typeof __lntRenderCheck !== "function")
        return;
    var div = document.createElement("div");
    div.innerHTML = '<a id="anchor" href="x">t</a><select id="sel"><option>1</option><option>2</option></select><input id="in"><input id="box" type="checkbox">';
    document.body.appendChild(div);
    __lntRenderCheck();
    __lntSerialize();
    ok(__lntRenderCheck() === false, "changed after a serialize alone");
    var reads = div.innerHTML.length + document.getElementById("in").value.length + document.getElementById("sel").selectedIndex + document.body.offsetWidth;
    ok(__lntRenderCheck() === false, "changed after reads only (" + reads + ")");
    div.setAttribute("title", "x");
    ok(__lntRenderCheck() === true, "attribute change not seen");
    ok(__lntRenderCheck() === false, "attribute change seen twice");
    document.getElementById("anchor").firstChild.data = "u";
    ok(__lntRenderCheck() === true, "text change not seen");
    div.appendChild(document.createElement("span"));
    ok(__lntRenderCheck() === true, "child insertion not seen");
    document.getElementById("in").value = "typed";
    ok(__lntRenderCheck() === true, "input value change not seen");
    document.getElementById("box").checked = true;
    ok(__lntRenderCheck() === true, "checkbox change not seen");
    document.getElementById("sel").selectedIndex = 1;
    ok(__lntRenderCheck() === true, "select change not seen");
    location.hash = "#anchor";
    ok(__lntRenderCheck() === true, "fragment change not seen");
    ok(__lntRenderCheck() === false, "fragment change seen twice");
}
