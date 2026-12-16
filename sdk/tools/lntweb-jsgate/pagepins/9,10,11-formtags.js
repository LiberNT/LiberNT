/*
 * PROJECT:     LiberNT HTML document
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     JS gate pin of form.tags as measured on Windows 11 on 2026-12-13: the collection of the descendants
 *              of a form that have the tag given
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
    var f = document.createElement("form"), r;
    f.innerHTML = "<div><input name=\"a\"><select><option>1</option></select><input name=\"b\"></div>";
    ok(Object.prototype.hasOwnProperty.call(HTMLFormElement.prototype, "tags"), "tags is a member of HTMLFormElement.prototype");
    r = f.tags("input");
    ok(r && r.length === 2 && r[0] === f.getElementsByTagName("input")[0] && r[1].name === "b", "form.tags gives the descendants of the tag: " + r);
    ok(f.tags("option").length === 1 && f.tags("form").length === 0, "a tag inside the form is found, the form itself is no descendant");
}
