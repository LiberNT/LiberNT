/*
 * PROJECT:     LiberNT HTML document
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     JS gate pin: a select gives each of its options by index, also past the first 64 and for options added later
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
function run_tests() {
    var html = "<select id='list'>", i, list, option, wrong = -1;

    for (i = 0; i < 70; i++)
        html += "<option value='" + i + "'>" + i + "</option>";
    document.body.innerHTML = html + "</select>";
    list = document.getElementById("list");
    ok(list[69] === list.getElementsByTagName("option")[69], "list[69] = " + list[69]);

    for (i = 70; i < 300; i++) {
        option = document.createElement("option");
        option.value = String(i);
        list.appendChild(option);
    }
    for (i = 0; i < 300 && wrong < 0; i++)
        if (!list[i] || list[i].value !== String(i))
            wrong = i;
    ok(wrong === -1, "list[" + wrong + "] is not the option");
    ok(!list[300], "list[300] = " + list[300]);
}
