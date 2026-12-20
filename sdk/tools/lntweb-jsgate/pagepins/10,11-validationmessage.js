/*
 * PROJECT:     LiberNT HTML document
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     JS gate pin of validationMessage and willValidate as measured on Windows 11 on 2026-12-13 (modes 10
 *              and 11): the text of the first flag that fails, empty when nothing fails or the text was not given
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
    var i, r, made = [];
    function make(tag, attrs) {
        var el = document.createElement(tag), k;
        for (k in attrs)
            el.setAttribute(k, attrs[k]);
        document.body.appendChild(el);
        made.push(el);
        return el;
    }
    function message(el) { return el.validationMessage; }
    ok(Object.prototype.hasOwnProperty.call(HTMLInputElement.prototype, "validationMessage")
       && Object.prototype.hasOwnProperty.call(HTMLButtonElement.prototype, "validationMessage")
       && Object.prototype.hasOwnProperty.call(HTMLSelectElement.prototype, "validationMessage")
       && Object.prototype.hasOwnProperty.call(HTMLTextAreaElement.prototype, "validationMessage")
       && Object.prototype.hasOwnProperty.call(HTMLObjectElement.prototype, "validationMessage"),
       "validationMessage is a member of the button, input, select, textarea and object prototypes");
    i = make("input", { required: "required" });
    ok(message(i) === "This is a required field", "an empty required input: " + message(i));
    i.value = " ";
    ok(message(i) === "", "a required input with one space: " + message(i));
    i.value = "abc";
    i.removeAttribute("required");
    ok(message(i) === "", "a valid input: " + message(i));
    i.setAttribute("pattern", "[0-9]+");
    i.setAttribute("title", "digits");
    ok(message(i) === "You must use this format: digits", "a pattern mismatch: " + message(i));
    i.removeAttribute("pattern");
    i = make("input", { type: "email" });
    i.value = "abc";
    ok(message(i) === "You must enter a valid email address", "an email mismatch: " + message(i));
    i.value = "a@b.example.org";
    ok(message(i) === "", "a valid email: " + message(i));
    i = make("input", { type: "number", min: "5", max: "5" });
    i.value = "3";
    ok(message(i) === "Please enter a value greater than 5", "a number under the min: " + message(i));
    i.value = "7";
    ok(message(i) === "Please enter a value less than 5", "a number over the max: " + message(i));
    i.value = "abc";
    ok(message(i) === "", "a number field holding text: " + message(i));
    i = make("select", { required: "required" });
    ok(message(i) === "You must choose an item from the list", "a required select: " + message(i));
    i = make("input", { type: "checkbox", required: "required" });
    ok(message(i) === "You must select this checkbox", "a required checkbox: " + message(i));
    i = make("input", { type: "radio", required: "required" });
    ok(message(i) === "You must choose an option", "a required radio: " + message(i));
    i = make("textarea", { required: "required" });
    ok(message(i) === "This is a required field", "a required textarea: " + message(i));
    ok(make("button").willValidate === false && make("object").willValidate === false && make("input").willValidate === true,
       "a button and an object are not validated, an input is");
    for (i = 0; i < made.length; i++)
        made[i].parentNode.removeChild(made[i]);
}
