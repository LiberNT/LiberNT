/*
 * PROJECT:     LiberNT HTML document
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     JS gate pin of document.implementation.hasFeature (Wine's es5 builtin_func for the shape of
 *              the function, and the Windows 11 measurement measure_IE5, measure_IE8, measure_IE9,
 *              measure_IE10, measure_IE11 for its answers by document mode), in document modes 5, 7, 8, 9,
 *              10 and 11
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
    var v = document.documentMode, impl = document.implementation, f = impl.hasFeature, bad = [], i, j, name, ver, want, got;
    var table = { core: ["", "1.0", "2.0"], xml: ["", "1.0", "2.0"], html: ["", "1.0", "2.0"], xhtml: ["", "1.0", "2.0"],
                  views: ["", "2.0"], events: ["", "2.0", "3.0"], uievents: ["", "3.0"], mouseevents: ["", "2.0", "3.0"],
                  htmlevents: ["", "2.0", "3.0"], mutationevents: ["", "2.0", "3.0"], range: ["", "2.0"], traversal: ["", "2.0"] };
    var names = ["Core", "core", "XML", "xml", "HTML", "html", "XHTML", "xhtml", "XHTML1", "xhtml1", "Views", "views", "StyleSheets", "stylesheets",
                 "CSS", "css", "CSS1", "CSS2", "CSS2.1", "CSS3", "CSS3Colors", "CSS3Selectors", "Events", "events", "UIEvents", "MouseEvents",
                 "HTMLEvents", "MutationEvents", "MutationNameEvents", "KeyboardEvents", "TouchEvents", "Text", "TextEvents", "Location", "Window",
                 "Document", "Element", "HTMLDocument", "Range", "Traversal", "LS", "LS-Load", "LS-Save", "LoadSave", "XPath", "SVG", "MathML",
                 "DOM", "dom", "DOM1", "DOM2", "DOM3", "test", "TEST", "wineTest", "Winetest", "HTTP", "http", "ECMAScript", "JScript", "VBScript",
                 "Selectors", "SelectorsAPI", "Forms", "Obsolete", "Validation", "WebSQL", "IndexedDB", "WebSocket", "Canvas", "Audio", "Video",
                 "Geolocation", "WebSockets", "Workers", "FileAPI", "XHR", "XMLHttpRequest"];
    var vers = ["", "1.0", "1", "2.0", "2", "2.1", "3.0", "3", "4.0", "5.0", "11.0", "test", "HTML", "*"];
    if (v < 9)
        table = { html: ["", "1.0"] };
    else if (v >= 11)
        table.css2 = ["", "2.0"];
    for (i = 0; i < names.length; i++) {
        for (j = 0; j <= vers.length; j++) {
            name = names[i];
            ver = j < vers.length ? vers[j] : null;
            want = (table[name.toLowerCase()] || []).indexOf(ver === null ? "" : ver) >= 0;
            got = f.call(impl, name, ver);
            if (got !== want && bad.length < 5)
                bad.push(name + "," + ver + "=" + got);
        }
    }
    ok(bad.length === 0, "hasFeature answers that differ from the measurement: " + bad.join(" ; "));
    if (v >= 9) {
        ok(f instanceof Function && Object.getPrototypeOf(f) === Function.prototype, "hasFeature is a function of the script");
        ok(!f.hasOwnProperty("length") && f.length === 0, "hasFeature has an own length or another length");
        ok("" + f === "\nfunction hasFeature() {\n    [native code]\n}\n", "hasFeature prints " + ("" + f));
    }
}
