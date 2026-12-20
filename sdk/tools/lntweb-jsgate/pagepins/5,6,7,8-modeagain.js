/*
 * PROJECT:     LiberNT HTML document
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     JS gate pin of the entry points of the host in a page of the old document modes when the host
 *              comes back after a mutation of the document (the guest: htmllocation and the script suite): the
 *              document mode is read again through the methods of the page, which are host objects there, and
 *              nothing recurses. The cache of the modes is cleared when the observer of the mutations of the
 *              document gets its records, so the pin mutates the document and then drains as the host does.
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
function run_tests() {
    try {
        checks();
    } catch (e) {
        ok(false, "exception: " + e);
    }
}

function drain() {
    var node = document.createElement("i");
    document.body.appendChild(node);
    document.body.removeChild(node);
    if (typeof __lntDrain === "function")
        __lntDrain();
}

function checks() {
    var text = "", err = null, before, v = document.documentMode, meta, kept;
    /* this check runs as the load handler of the page: the host's ready must not fire that again */
    document.body.onload = null;
    try {
        drain();
        text += __lntRenderCheck();
        drain();
        text += __lntSerialize().length;
        drain();
        __lntReady();
        drain();
        text += __lntBridge(location, "IHTMLLocation", "toString", 0, []);
        text += __lntBridge(document.body, "IHTMLElement", "tagName", 1, []);
        text += typeof document.querySelector("body");
        text += typeof document.createElement("div");
    } catch (e) {
        err = e;
    }
    ok(err === null, "the entry points of the host run when it comes back: " + (err && (err + " " + err.number)));
    before = typeof document.querySelectorAll + " " + typeof document.createElement + " " + typeof location.toString + " " +
            typeof document.body.getAttribute;
    ok(before === "object object object object" && typeof document.querySelector("body").nodeType === "number" &&
       [1, 2].join("-") === "1-2" && document.createElement("div").localName === "div",
       "the methods of the page are host objects again, and the page still runs: " + before);
    /* the mode is read again once the host's job took the record of a mutation: a meta element that asks for the
       mode 11, put first in the head, changes the mode of the page then and not before */
    meta = document.createElement("meta");
    meta.setAttribute("http-equiv", "x-ua-compatible");
    meta.setAttribute("content", "IE=Edge");
    document.head.insertBefore(meta, document.head.firstChild);
    kept = document.documentMode;
    ok(kept === v, "before the job the mode is the one read: " + kept);
    err = null;
    try { drain(); kept = document.documentMode; } catch (e) { err = e; kept = -1; }
    ok(err === null && kept === 11, "after the job the mode is read again: " + kept + (err ? " " + err : ""));
}
