/*
 * PROJECT:     LiberNT HTML document
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     JS gate pin of link.styleSheet as measured on Windows 11 on 2026-12-13: below the mode 11 a link
 *              answers a style sheet, also for a file that does not exist, and HTMLLinkElement.prototype owns the
 *              member; in the mode 11 a link has no styleSheet, nor a style element, and their prototypes do not
 *              own the member, while the sheet of a style element is an object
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
    var own = function (o, k) { return Object.prototype.hasOwnProperty.call(o, k); };
    var tag = function (o) { return Object.prototype.toString.call(o); };
    var link = document.createElement("link"), missing = document.createElement("link"), style = document.createElement("style"), r, s, names, lost = "", i;
    if (document.documentMode < 11) {
        ok(own(HTMLLinkElement.prototype, "styleSheet"), "HTMLLinkElement.prototype owns styleSheet");
        r = link.styleSheet;
        s = style.styleSheet;
        ok(r !== null && typeof r === "object", "a link answers a style sheet: " + typeof r);
        ok(s !== null && typeof s === "object" && tag(r) === tag(s),
           "of the same kind as the style sheet of a style element: " + tag(r) + " against " + tag(s));
        ok(link.styleSheet === link.styleSheet, "the same object each time");
        r = missing.styleSheet;
        ok(r !== null && typeof r === "object" && tag(r) === tag(s),
           "a link without a file answers one too: " + tag(r));
        names = ["href", "title", "type", "media", "disabled", "parentStyleSheet", "owningElement", "readOnly", "imports", "id", "cssText", "rules", "addRule", "removeRule"];
        for (i = 0; r && i < names.length; i++)
            if (!(names[i] in r))
                lost += " " + names[i];
        ok(lost === "", "with the members of a style sheet:" + lost);
    } else {
        ok(typeof link.styleSheet === "undefined" && typeof missing.styleSheet === "undefined", "in the mode 11 a link has no styleSheet: " + typeof link.styleSheet);
        ok(!own(HTMLLinkElement.prototype, "styleSheet"), "and HTMLLinkElement.prototype does not own the member");
        ok(typeof style.styleSheet === "undefined", "a style element has no styleSheet either: " + typeof style.styleSheet);
        ok(!own(HTMLStyleElement.prototype, "styleSheet"), "and HTMLStyleElement.prototype does not own the member");
        document.head.appendChild(style);
        ok(typeof style.sheet === "object" && style.sheet !== null, "while the sheet of a style element is an object: " + typeof style.sheet);
    }
}
