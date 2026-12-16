/*
 * PROJECT:     LiberNT HTML document
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     An interface without a constructor is an object on the window, not a function (es5.js prototypes, documentmode.js DOMException)
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
function run_tests() {
    var names = ["HTMLElement", "HTMLImageElement", "HTMLOptionElement", "Element", "Node", "Event", "DOMImplementation", "Navigator"], i, desc;
    var fragment;

    for (i = 0; i < names.length; i++) {
        ok(typeof window[names[i]] === "object", "typeof " + names[i] + " = " + typeof window[names[i]]);
        ok(Object.prototype.toString.call(window[names[i]]) === "[object " + names[i] + "]", names[i] + " reads " + window[names[i]]);
        desc = Object.getOwnPropertyDescriptor(window[names[i]], "prototype");
        ok(!desc.writable && !desc.enumerable && !desc.configurable, names[i] + ".prototype can change");
        ok(window[names[i]].prototype.constructor === window[names[i]], names[i] + ".prototype.constructor");
    }
    ok(Object.getPrototypeOf(DOMImplementation) === Object.prototype, "the prototype of DOMImplementation");
    ok(typeof Image === "function" && typeof Option === "function" && typeof XMLHttpRequest === "function", "Image, Option and XMLHttpRequest are functions");
    ok(new Image() instanceof HTMLImageElement, "new Image() is no HTMLImageElement");
    ok(document.body instanceof HTMLBodyElement && document.body instanceof Node, "the body is no Node");
    ok(!(navigator instanceof HTMLElement) && !(null instanceof HTMLElement), "navigator is an HTMLElement");
    fragment = document.createDocumentFragment();
    fragment.appendChild(document.createElement("b"));
    ok(fragment.cloneNode(true).firstChild.tagName === "B", "a fragment is cloned");
    ok(document.implementation.createHTMLDocument("x").body !== null, "a document is made");
}
