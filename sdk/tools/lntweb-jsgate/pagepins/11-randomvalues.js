/*
 * PROJECT:     LiberNT HTML document
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     JS gate pin: the bytes of msCrypto.getRandomValues do not come from the Math.random of the page
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
function run_tests() {
    var calls = 0, random = Math.random, bytes = new Uint8Array(32), sum = 0, i;

    Math.random = function () { calls++; return 0; };
    try {
        window.msCrypto.getRandomValues(bytes);
    } finally {
        Math.random = random;
    }
    for (i = 0; i < bytes.length; i++)
        sum += bytes[i];
    ok(calls === 0, "getRandomValues called Math.random " + calls + " times");
    ok(sum !== 0, "getRandomValues left 32 zero bytes");
}
