/*
 * PROJECT:     LiberNT HTML document
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     JS gate pin of a host method below document mode 9 (Wine's documentmode builtin_obj and the
 *              Windows 11 measurement inst_IE5, inst_IE7, inst_IE8): it is a host object, not a function
 *              of the script; it has call and apply only, each a fresh object of the same kind that runs
 *              the method when it is called as a member; in document modes 5, 6, 7 and 8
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
    var div = document.createElement("div"), f = document.createElement, method, e, r, a, i;
    var methods = ["document.createElement", document.createElement, "div.click", div.click,
                   "document.getElementById", document.getElementById, "window.setTimeout", window.setTimeout];
    for (i = 0; i < methods.length; i += 2) {
        method = methods[i + 1];
        ok(method instanceof Object === false, methods[i] + " is an instance of Object");
        ok(method instanceof Function === false, methods[i] + " is an instance of Function");
        ok(typeof method === "object", "typeof " + methods[i] + " is " + typeof method);
        ok(method.constructor === undefined, "the constructor of " + methods[i] + " is " + method.constructor);
        ok(method.hasOwnProperty === undefined, methods[i] + " has a hasOwnProperty");
        ok(Object.prototype.toString.call(method) === "[object Object]", "Object.prototype.toString of " + methods[i] + " is " + Object.prototype.toString.call(method));
    }
    ok(document.createElement === document.createElement, "document.createElement is another object on a second read");
    ok(div.click === div.click, "div.click is another object on a second read");
    ok("" + document.createElement === "\nfunction createElement() {\n    [native code]\n}\n", "document.createElement prints " + ("" + document.createElement));
    ok(div.click.call(div) === undefined && div.click.apply(div) === undefined, "call and apply run the method");

    ok(!("arguments" in f) && !("caller" in f) && !("length" in f), "a host method has arguments, caller or length");
    ok(f.call instanceof Function === false && f.apply instanceof Function === false, "call and apply of a host method are instances of Function");
    ok(!("call" in f.call) && !("apply" in f.call) && !("call" in f.apply) && !("apply" in f.apply), "call and apply of a host method have call or apply");
    ok(f.apply !== f.apply, "apply of a host method is the same object on a second read");
    a = f.apply;
    ok(!("arguments" in a) && !("length" in a) && !("call" in a) && !("apply" in a), "apply of a host method has arguments, length, call or apply");
    ok(f.call + "" === "\nfunction call() {\n    [native code]\n}\n", "call of a host method prints " + f.call);
    ok(f.apply + "" === "\nfunction apply() {\n    [native code]\n}\n", "apply of a host method prints " + f.apply);
    ok(f.call(document, "div").tagName === "DIV", "call of a host method ran it");
    ok(f.apply(document, ["span"]).tagName === "SPAN", "apply of a host method ran it");

    e = 0;
    try {
        a(document, ["style"]);
    } catch (ex) {
        e = ex.number;
    }
    ok(e === 0xa01b6 - 0x80000000, "apply of a host method called without its method threw " + e);
    e = 0;
    try {
        document.createElement.call(Object, "div");
    } catch (ex) {
        e = ex.number;
    }
    ok(e === 0xa0005 - 0x80000000, "call of a host method on the Object of the script threw " + e);
    e = 0;
    try {
        document.createElement.call(null, "div");
    } catch (ex) {
        e = ex.number;
    }
    ok(e === 0xa0005 - 0x80000000, "call of a host method with a null object threw " + e);
    e = 0;
    try {
        document.createElement.call();
    } catch (ex) {
        e = ex.number;
    }
    ok(e === 0xa0005 - 0x80000000, "call of a host method without an object threw " + e);
    e = 0;
    try {
        document.createElement.apply(document, "div");
    } catch (ex) {
        e = ex.number;
    }
    ok(e === 0xa0005 - 0x80000000, "apply of a host method with a string threw " + e);

    var detached = document.createElement, read = div.getAttribute, count, k, timer;
    div.setAttribute("title", "t");
    ok(detached("div").tagName === "DIV", "a host method read into a variable still runs on its object");
    ok((document.createElement)("span").tagName === "SPAN", "a host method in parentheses still runs on its object");
    ok(read("title") === "t", "getAttribute read into a variable answers for its element: " + read("title"));
    ok(f.prototype === undefined && f.name === undefined, "a host method has a prototype or a name");
    count = 0;
    for (k in f)
        count++;
    ok(count === 0, "for-in over a host method lists " + count + " members");
    ok(f.call !== Function.prototype.call && f.apply !== Function.prototype.apply, "call and apply of a host method are those of Function.prototype");
    ok(f.call.call === undefined && f.apply.apply === undefined, "call and apply of a host method have call or apply");
    ok(detached === f, "a host method read twice is another object");
    ok(f.call(document, "div", "extra").tagName === "DIV", "an extra argument of call is not ignored");
    e = 0;
    try {
        f.call(f, document, "div");
    } catch (ex) {
        e = ex.number;
    }
    ok(e === 0xa0005 - 0x80000000, "call of a host method with itself as the object threw " + e);
    e = 0;
    try {
        f.apply(document, { 0: "div", length: 1 });
    } catch (ex) {
        e = ex.number;
    }
    ok(e === 0xa01ae - 0x80000000, "apply of a host method with an object of the script threw " + e);
    ok(f.apply(document, null) !== undefined && f.apply(document, []) !== undefined && f.apply(document, arguments) !== undefined, "apply of a host method without arguments or with an arguments object gives an element");
    timer = window.setTimeout;
    ok(typeof timer === "object" && !("call" in timer) && !("apply" in timer), "a function of the window has call or apply: " + typeof timer);
    ok(f.apply({}, ["div"]) === undefined && f.apply(window, ["div"]) === undefined && f.apply(div, ["div"]) === undefined,
       "apply of a host method on an object the method refuses gives undefined");
    e = 0;
    try {
        f.call(window, "div");
    } catch (ex) {
        e = ex.number;
    }
    ok(e === 0xa0005 - 0x80000000, "call of a host method on the window threw " + e);
    e = 0;
    try {
        f.call(div, "div");
    } catch (ex) {
        e = ex.number;
    }
    ok(e === 0xa0005 - 0x80000000, "call of a host method on an element threw " + e);
    e = 0;
    try {
        new f();
    } catch (ex) {
        e = ex.number;
    }
    ok(e === 0xa01b6 - 0x80000000, "new with a host method threw " + e);
    e = 0;
    try {
        Function.prototype.toString.call(document.createElement);
    } catch (ex) {
        e = ex.number;
    }
    ok(e === 0xa138a - 0x80000000, "Function.prototype.toString on a host method threw " + e);
    ok(Function.prototype.toString.call(function foo() { return 1; }).indexOf("function foo()") === 0, "Function.prototype.toString on a function of the script still prints it");

    ok((function () { return typeof this; }).call(1) === "object" && (function () { return arguments.length; }).apply(null, [1, 2]) === 2, "call and apply of a function of the script are not changed");
}
