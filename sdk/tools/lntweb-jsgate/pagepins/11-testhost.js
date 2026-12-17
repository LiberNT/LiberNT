/*
 * PROJECT:     LiberNT HTML document
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     JS gate pin of the members of the test host that Wine's es5 reads and the stub of external
 *              ported from script.c (testVars, objWithMethod, testHostContext): each is there, and each
 *              answers the page as the test reads it, in document mode 11
 * COPYRIGHT:   Copyright 2008-2018 Jacek Caban for CodeWeavers (the checks taken from Wine's mshtml tests)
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
    var calls = 0, obj;
    ok(typeof external.testVars === "function" && typeof external.objWithMethod === "object" && typeof external.testHostContext === "function",
       "the test host has testVars, objWithMethod and testHostContext: " + typeof external.testVars + ", " + typeof external.objWithMethod);
    external.objWithMethod.func(42);
    ok(external.objWithMethod === external.objWithMethod && typeof external.objWithMethod.func === "function", "objWithMethod is the same object on two reads");
    (function () {
        function foo() {}
        foo.prototype.foo = 13;
        obj = new foo();
        obj.Foo = 42;
        obj.aBc = 1;
        obj.abC = 2;
        obj.Bar = 3;
    })();
    external.testVars(document.body, obj);
    ok(!("Foo" in obj) && obj.foo === 13, "testVars deleted Foo and left foo of the prototype: " + obj.Foo + ", " + obj.foo);
    external.testHostContext(true).call(Object.create(Function.prototype), 137, 0, [137]);
    [137].forEach(external.testHostContext(false), null);
    [137].forEach(function () { calls++; });
    ok(calls === 1, "the callback of forEach ran " + calls + " times");
}
