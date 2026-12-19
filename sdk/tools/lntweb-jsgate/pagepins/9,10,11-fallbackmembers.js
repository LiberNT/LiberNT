/*
 * PROJECT:     LiberNT HTML document
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     JS gate pin of the members the page set-up installs from the layout table alone (no compat
 *              entry): their values in document modes 9, 10 and 11, as they are on the tree before the set-up
 *              was made to build one set of sample objects per document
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
    ok(navigator.cookieEnabled === true, "navigator.cookieEnabled = " + navigator.cookieEnabled);
    ok(navigator.appCodeName === "Mozilla", "navigator.appCodeName = " + navigator.appCodeName);
    ok(navigator.onLine === true, "navigator.onLine = " + navigator.onLine);
    ok(navigator.cpuClass === undefined, "navigator.cpuClass = " + navigator.cpuClass);
    ok(typeof navigator.javaEnabled === "function", "typeof navigator.javaEnabled = " + typeof navigator.javaEnabled);
    ok(navigator.connectionSpeed === undefined, "navigator.connectionSpeed = " + navigator.connectionSpeed);

    ok(document.readyState === "complete", "document.readyState = " + document.readyState);
    ok(document.onplay === null, "document.onplay = " + document.onplay);
    ok(document.onwaiting === null, "document.onwaiting = " + document.onwaiting);
    ok(document.createProcessingInstruction === undefined, "document.createProcessingInstruction = " + document.createProcessingInstruction);
    document.onplay = function () {};
    ok(typeof document.onplay === "function", "document.onplay after a function was set = " + document.onplay);
    document.onplay = null;
    ok(document.onplay === null, "document.onplay after null was set = " + document.onplay);

    var img = document.createElement("img");
    ok(img.naturalWidth === undefined, "img.naturalWidth = " + img.naturalWidth);
    ok(img.naturalHeight === undefined, "img.naturalHeight = " + img.naturalHeight);
    ok(img.border === null, "img.border = " + img.border);
    ok(img.nameProp === "", "img.nameProp = " + img.nameProp);
    ok(img.mimeType === "", "img.mimeType = " + img.mimeType);
    img.border = "3";
    ok(img.border === "3", "img.border after \"3\" was set = " + img.border);

    var input = document.createElement("input");
    ok(input.indeterminate === null, "input.indeterminate = " + input.indeterminate);
    ok(input.status === null, "input.status = " + input.status);
    ok(input.selectionStart === 0, "input.selectionStart = " + input.selectionStart);
    ok(typeof input.setSelectionRange === "function", "typeof input.setSelectionRange = " + typeof input.setSelectionRange);
    ok(typeof input.createTextRange === "function", "input.createTextRange = " + input.createTextRange);

    var area = document.createElement("textarea");
    ok(area.cols === null, "textarea.cols = " + area.cols);
    ok(area.wrap === "", "textarea.wrap = " + area.wrap);

    var div = document.createElement("div");
    ok(typeof div.applyElement === "function", "div.applyElement = " + div.applyElement);
    ok(typeof div.clearAttributes === "function", "div.clearAttributes = " + div.clearAttributes);

    ok(history.length === 1, "history.length = " + history.length);
    ok(typeof history.back === "function", "typeof history.back = " + typeof history.back);

    var range = document.createRange();
    ok(range !== null && typeof range === "object", "document.createRange() = " + range);
    ok(range.collapsed === undefined, "range.collapsed = " + range.collapsed);
}
