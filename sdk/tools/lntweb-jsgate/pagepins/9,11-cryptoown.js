/*
 * PROJECT:     LiberNT HTML document
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     JS gate pin: there is no crypto on the window (as measured on Windows 11 on 2026-12-13), so a page
 *              can give the window one of its own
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
    var own, error = null;
    ok(typeof window.crypto === "undefined", "there is no crypto on the window");
    try {
        window.crypto = { own: 1 };
        own = window.crypto;
    } catch (e) {
        own = undefined;
        error = String(e);
    }
    ok(error === null && typeof own === "object" && own !== null && own.own === 1,
       "a page can give the window a crypto of its own: " + (error ? error : typeof own));
    ok(typeof window.msCrypto === (document.documentMode >= 11 ? "object" : "undefined"), "msCrypto is not touched by it");
}
