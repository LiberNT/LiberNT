/*
 * PROJECT:     LiberNT HTML document
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     JS gate pin of animation frame requests (Wine's dom.js animation_frame): their ids are not timer ids
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
function run_tests() {
    var calls = [], id, cancelled, i;
    id = requestAnimationFrame(function (time) { calls.push(typeof time + (this === window) + arguments.length); });
    clearTimeout(id);
    clearInterval(id);
    cancelled = requestAnimationFrame(function () { calls.push("cancelled"); });
    cancelAnimationFrame(cancelled);
    for (i = 0; i < __timers.length; i++)
        __lntFire(__timers[i]);
    ok(calls.join() === "numbertrue1", "animation frames ran as " + calls.join());
}
