/*
 * PROJECT:     LiberNT HTML document
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     JS gate pin of ProgressEvent.initProgressEvent in document mode 11 (Wine's es5
 *              initProgressEvent): it sets whether the length is computable and the loaded and total
 *              measures, each time it is called
 * COPYRIGHT:   Copyright 2018 Jacek Caban for CodeWeavers (the checks taken from Wine's mshtml tests)
 *              Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
function run_tests() {
    try {
        checks();
    } catch (e) {
        ok(false, "exception: " + e);
    }
}

function checks() {
    var e = document.createEvent("ProgressEvent");
    ok(document.documentMode === 11 && Object.prototype.toString.call(e) === "[object ProgressEvent]", "the event is " + e);
    e.initProgressEvent("loadend", false, false, true, 13, 42);
    ok(e.lengthComputable === true, "lengthComputable = " + e.lengthComputable);
    ok(e.loaded === 13, "loaded = " + e.loaded);
    ok(e.total === 42, "total = " + e.total);
    e.initProgressEvent("loadstart", false, false, false, 99, 50);
    ok(e.lengthComputable === false, "lengthComputable after a second call = " + e.lengthComputable);
    ok(e.loaded === 99, "loaded after a second call = " + e.loaded);
    ok(e.total === 50, "total after a second call = " + e.total);
    ok(typeof document.createEvent("Event").initProgressEvent === "undefined", "a plain Event has no initProgressEvent");
}
