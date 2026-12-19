/*
 * PROJECT:     LiberNT HTML document
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     JS gate pin of createTextRange of a button, an input and a textarea and of select of an input and a
 *              textarea: the text of the range is the button's text or the value (measured on Windows 11 on
 *              2026-12-13), and select selects the whole value
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
function run_tests() {
    try {
        checks();
    } catch (e) {
        ok(false, "exception: " + e);
    }
}

function own(object, name) {
    return Object.prototype.hasOwnProperty.call(object, name);
}

function checks() {
    var b = document.createElement("button"), i = document.createElement("input"), t = document.createElement("textarea"), r;
    document.body.appendChild(b);
    document.body.appendChild(i);
    document.body.appendChild(t);
    b.innerHTML = "But<b>x</b>ton";
    i.value = "hello";
    t.value = "wor\nld";
    ok(own(HTMLButtonElement.prototype, "createTextRange") && own(HTMLInputElement.prototype, "createTextRange")
       && own(HTMLTextAreaElement.prototype, "createTextRange"), "createTextRange is a member of the button, input and textarea prototypes");
    ok(own(HTMLInputElement.prototype, "select") && own(HTMLTextAreaElement.prototype, "select"), "select is a member of the input and textarea prototypes");
    r = b.createTextRange();
    ok(r && r.text === "Butxton", "the text range of a button has the text of the button: " + r);
    ok(i.createTextRange().text === "hello", "the text range of an input has the value: " + i.createTextRange().text);
    ok(t.createTextRange().text === "wor\nld", "the text range of a textarea has the value: " + t.createTextRange().text);
    i.setSelectionRange(1, 2);
    i.select();
    ok(i.selectionStart === 0 && i.selectionEnd === 5, "select of an input selects the whole value: " + i.selectionStart + "-" + i.selectionEnd);
    t.setSelectionRange(1, 2);
    t.select();
    ok(t.selectionStart === 0 && t.selectionEnd === 6, "select of a textarea selects the whole value: " + t.selectionStart + "-" + t.selectionEnd);
}
