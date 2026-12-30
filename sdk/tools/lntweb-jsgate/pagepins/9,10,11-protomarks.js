/*
 * PROJECT:     LiberNT HTML document
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     JS gate pin of the prototypes of the elements and of the document as Wine's documentmode reads
 *              them from the mode 9 on: the set-up of the images, inputs, links and the document leaves no
 *              member of its own on them, while the load of a set src or href and the fix-ups of a created
 *              element still happen
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
function run_tests() {
    try {
        checks();
    } catch (e) {
        ok(false, "exception: " + e);
    }
}

function marks(object) {
    var names, i, text = "", p;
    for (p = Object.getPrototypeOf(object); p; p = Object.getPrototypeOf(p)) {
        names = Object.getOwnPropertyNames(p);
        for (i = 0; i < names.length; i++)
            if (names[i].indexOf("__lnt") === 0)
                text += " " + names[i];
    }
    return text;
}

function fires(element, set) {
    var fired = "", probe = window.setTimeout(function () {}, 0), i;
    element.onload = function () { fired = "load"; };
    element.onerror = function () { fired = "error"; };
    set();
    for (i = 1; i <= 4; i++)
        __lntFire(probe + i);
    return fired;
}

function checks() {
    var img = document.createElement("img"), link = document.createElement("link"), r;
    r = fires(img, function () { img.setAttribute("src", "protomarks.png"); });
    ok(r === "load" || r === "error", "the src of an image starts its load (" + r + ")");
    r = fires(link, function () { link.setAttribute("rel", "stylesheet"); link.setAttribute("href", "protomarks.css"); });
    ok(r === "load" || r === "error", "the href of a stylesheet link starts its load (" + r + ")");
    r = document.createElement("body").bgColor;
    ok(typeof r === "string", "a created body has bgColor (" + r + ")");
    r = marks(img);
    ok(r === "", "lntweb's marks on the prototypes of an image:" + r);
    r = marks(document.createElement("input"));
    ok(r === "", "lntweb's marks on the prototypes of an input:" + r);
    r = marks(link);
    ok(r === "", "lntweb's marks on the prototypes of a link:" + r);
    r = marks(document);
    ok(r === "", "lntweb's marks on the prototypes of the document:" + r);
}
