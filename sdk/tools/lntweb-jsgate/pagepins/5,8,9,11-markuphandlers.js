/*
 * PROJECT:     LiberNT HTML document
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The handlers in markup that a script inserts run, and the place of insertAdjacentHTML is named in any case
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
function run_tests() {
    var host;

    function run(name, id) {
        var e = document.getElementById(id);

        window.ran = null;
        ok(e !== null, name + ": the element was not inserted");
        if (!e)
            return;
        e.click();
        ok(window.ran === id, name + ": the handler did not run, ran = " + window.ran);
    }

    document.body.innerHTML = "<div id='host'><b id='one' onclick='window.ran = this.id'>x</b></div>";
    run("innerHTML", "one");
    document.getElementById("one").outerHTML = "<b id='two' onclick='window.ran = this.id'>x</b>";
    run("outerHTML", "two");
    host = document.getElementById("host");
    host.insertAdjacentHTML("beforeEnd", "<b id='three' onclick='window.ran = this.id'>x</b>");
    run("insertAdjacentHTML beforeEnd", "three");
    host.insertAdjacentHTML("afterbegin", "<b id='four' onclick='window.ran = this.id'>x</b>");
    run("insertAdjacentHTML afterbegin", "four");
    ok(host.firstChild.id === "four" && host.lastChild.id === "three", "the order is " + host.firstChild.id + " " + host.lastChild.id);
    host.insertAdjacentText("AfterEnd", "text");
    ok(host.nextSibling && host.nextSibling.nodeType === 3 && host.nextSibling.data === "text", "insertAdjacentText AfterEnd");
}
