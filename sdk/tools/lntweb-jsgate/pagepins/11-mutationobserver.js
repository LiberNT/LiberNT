/*
 * PROJECT:     LiberNT HTML document
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     JS gate pin of MutationObserver in document mode 11 (Wine's documentmode MutationObserver): it is
 *              made with new or, given a function, without; without a function "Argument not optional"
 *              (0x8000ffff); a constructor has the shape the constructors test reads
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
function run_tests() {
    try {
        checks();
    } catch (e) {
        ok(false, "exception: " + e);
    }
}

function raises(f) {
    try {
        f();
        return null;
    } catch (e) {
        return e;
    }
}

function checks() {
    var number = -2147418113, good = 0, wrong = "", err, o, p, names;
    [[function () { MutationObserver(); }, "MutationObserver()"], [function () { new MutationObserver(); }, "new MutationObserver()"],
     [function () { new MutationObserver(1); }, "new MutationObserver(1)"], [function () { MutationObserver(1); }, "MutationObserver(1)"]].forEach(function (one) {
        err = raises(one[0]);
        if (err !== null && err.name === "TypeError" && err.message === "Argument not optional" && err.number === number)
            good++;
        else
            wrong += " [" + one[1] + " threw " + (err && (err + " " + err.number)) + "]";
    });
    ok(good === 4, "MutationObserver without a function raises Argument not optional in " + good + " of 4 cases:" + wrong);
    o = new MutationObserver(function () {});
    p = MutationObserver(function () {});
    ok(typeof o === "object" && o instanceof MutationObserver && typeof p === "object" && p instanceof MutationObserver &&
       Object.getPrototypeOf(p) === MutationObserver.prototype && typeof o.observe === "function" && typeof p.disconnect === "function",
       "made with new, or given a function without new, it is a MutationObserver: " + p);
    names = Object.getOwnPropertyNames(MutationObserver).join(",");
    ok(MutationObserver.prototype.constructor === MutationObserver && MutationObserver.hasOwnProperty("arguments") &&
       MutationObserver.arguments === null && MutationObserver.hasOwnProperty("caller") && MutationObserver.caller === null &&
       !MutationObserver.hasOwnProperty("length") && MutationObserver.toString() === "\nfunction MutationObserver() {\n    [native code]\n}\n",
       "and the constructor has the shape of the others: " + names);
    ok(renderWorks(), "and the tree's own use of it still works");
}

function renderWorks() {
    __lntRenderCheck();
    document.body.setAttribute("data-pin", "x");
    return __lntRenderCheck() === true && typeof __lntSerialize() === "string";
}
