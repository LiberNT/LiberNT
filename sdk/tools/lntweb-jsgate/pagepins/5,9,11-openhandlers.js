/*
 * PROJECT:     LiberNT HTML document
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Opening the document takes its event handlers away, and closing it keeps the ones set since
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
function run_tests() {
    var f = function () {};

    if (run_tests.ran)
        return;
    run_tests.ran = true;

    document.onclick = f;
    document.onkeydown = f;
    ok(document.onclick === f, "onclick was not set");
    document.open();
    ok(document.onclick === null && document.onkeydown === null, "onclick after open = " + document.onclick);
    document.onclick = f;
    document.close();
    ok(document.onclick === f, "onclick after close = " + document.onclick);
}
