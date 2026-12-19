/*
 * PROJECT:     LiberNT HTML document
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     JS gate pin: reset() and a reset button put the controls of a form back to their default state
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
function control(id) {
    return document.getElementById(id);
}

function state() {
    var options = control("list").getElementsByTagName("option"), chosen = "", i;

    for (i = 0; i < options.length; i++)
        if (options[i].selected)
            chosen += options[i].value;
    return [control("text").value, control("empty").value, control("box").checked, control("first").checked,
            control("second").checked, control("area").value, chosen, control("secret").value].join();
}

function change() {
    control("text").value = "b";
    control("empty").value = "z";
    control("box").checked = false;
    control("second").checked = false;
    control("first").checked = true;
    control("area").value = "two";
    control("list").getElementsByTagName("option")[2].selected = true;
    control("secret").value = "kept";
}

function run_tests() {
    var events = 0, stop = false;

    document.body.innerHTML = "<form id='form'><input id='text' value='a'><input id='empty'><input type='checkbox' id='box' checked>" +
        "<input type='radio' name='pick' id='first'><input type='radio' name='pick' id='second' checked>" +
        "<textarea id='area'>one</textarea><select id='list'><option value='1'>1</option><option value='2' selected>2</option>" +
        "<option value='3'>3</option></select><input type='hidden' id='secret' value='s'><input type='reset' id='button'></form>";
    control("form").onreset = function () { events++; return !stop; };

    change();
    control("form").reset();
    ok(state() === "a,,true,false,true,one,2,kept", "after reset(): " + state());
    ok(events === 1, "reset() fired " + events + " reset events");

    change();
    control("button").click();
    ok(state() === "a,,true,false,true,one,2,kept", "after a click on the reset button: " + state());
    ok(events === 2, "the click fired " + (events - 1) + " reset events");

    change();
    stop = true;
    control("button").click();
    ok(control("text").value === "b", "a cancelled reset changed the form: " + state());
}
