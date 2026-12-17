/*
 * PROJECT:     LiberNT HTML document
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     JS gate pin of the validity of an input by its minimum and maximum in document mode 11 (Wine's
 *              es5 input validation, and the constraint validation of the HTML standard): a number input
 *              under its minimum or over its maximum is not valid, and checkValidity tells it so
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
    var elem = document.createElement("input"), form = document.createElement("form"), fired = 0, target = null, type = "", seen;
    var listen = function (e) { fired++; target = e.target; type = e.type; };
    var input = function (attrs) {
        var el = document.createElement("input"), name;
        for (name in attrs)
            el.setAttribute(name, attrs[name]);
        el.addEventListener("invalid", listen);
        return el;
    };
    elem.setAttribute("type", "number");
    elem.setAttribute("min", "1");
    elem.setAttribute("max", "4");
    elem.addEventListener("invalid", listen);
    elem.value = 1;
    fired = 0;
    ok(elem.checkValidity() === true && fired === 0, "1 in 1 to 4 is valid and is not told: " + fired);
    elem.value = 0;
    fired = 0;
    ok(elem.checkValidity() === false && fired === 1 && target === elem && type === "invalid", "0 under 1 is not valid and is told once: " + fired + ", " + type);
    elem.value = 5;
    fired = 0;
    ok(elem.checkValidity() === false && fired === 1, "5 over 4 is not valid and is told once: " + fired);
    elem.value = 3.5;
    fired = 0;
    ok(elem.checkValidity() === true && fired === 0, "3.5 in 1 to 4 is valid: " + fired);
    elem.value = "";
    elem.value = "abc";
    ok(elem.checkValidity() === true, "a value that is no number is not held against the range: " + elem.value);
    seen = input({ type: "number", min: "2" });
    seen.value = "10";
    ok(seen.checkValidity() === true, "10 over a minimum of 2 alone is valid");
    seen.value = "1";
    fired = 0;
    ok(seen.checkValidity() === false && fired === 1, "1 under a minimum of 2 is not valid");
    seen = input({ type: "number", max: "4" });
    seen.value = "10";
    fired = 0;
    ok(seen.checkValidity() === false && fired === 1, "10 over a maximum of 4 alone is not valid");
    seen = input({ type: "text", min: "1", max: "4" });
    seen.value = "0";
    fired = 0;
    ok(seen.checkValidity() === true && fired === 0, "a text input has no range: " + fired);
    seen = input({ type: "range", min: "1", max: "4" });
    seen.value = "9";
    fired = 0;
    ok(seen.checkValidity() === false && fired === 1, "9 over the range of a range input is not valid");
    seen = input({ type: "number", min: "1", max: "4" });
    seen.value = "5";
    form.appendChild(seen);
    fired = 0;
    ok(form.checkValidity() === false && fired === 1 && target === seen, "the form of an invalid control is not valid and the control is told: " + fired);
    seen.value = "2";
    fired = 0;
    ok(form.checkValidity() === true && fired === 0, "the form of valid controls is valid: " + fired);
}
