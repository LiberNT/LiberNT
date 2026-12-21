/*
 * PROJECT:     LiberNT HTML document
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A function declared in a block is one object, inside the block and after it
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
function run_tests() {
    var before, loop = [], i, inner;

    function f() { return 1; }
    before = f;
    {
        inner = f;
        function f() { return 2; }
    }
    ok(inner === f, "the function of the block and the one after it differ");
    ok(before !== f && f() === 2, "f() = " + f());
    for (i = 0; i < 3; i++) {
        loop[i] = g;
        function g() {}
        ok(g === loop[i], "turn " + i + ": the function changed inside the block");
    }
    ok(loop[0] !== loop[1] && loop[1] !== loop[2], "the turns of a loop share a function");
    ok(g === loop[2], "the function after the loop is not the one of the last turn");
}
