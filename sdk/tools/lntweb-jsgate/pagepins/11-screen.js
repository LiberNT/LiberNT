/*
 * PROJECT:     LiberNT HTML document
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     JS gate pin of the screen object in document mode 11 (Wine's es5 screen): width is an accessor
 *              of Screen.prototype, enumerable and configurable, without a setter, and not an own member of
 *              the screen; the other members follow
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
    var o = screen, names = ["width", "height", "availWidth", "availHeight", "colorDepth", "pixelDepth"], desc, i, n = 0, k;
    ok(document.documentMode === 11, "the document mode is " + document.documentMode);
    ok(!o.hasOwnProperty("width") && !o.hasOwnProperty("height"), "the screen has width or height as its own members");
    for (i = 0; i < names.length; i++)
        ok(Screen.prototype.hasOwnProperty(names[i]), names[i] + " is not a member of Screen.prototype");
    desc = Object.getOwnPropertyDescriptor(Screen.prototype, "width");
    ok(!("value" in desc) && !("writable" in desc) && desc.enumerable === true && desc.configurable === true, "the descriptor of width");
    ok(Object.getPrototypeOf(desc.get) === Function.prototype && "set" in desc && desc.set === undefined, "the accessor of width");
    ok(desc.get.call(o) === o.width, "the getter of width answers " + desc.get.call(o) + " for the screen, the member " + o.width);
    for (k in o)
        if (names.indexOf(k) >= 0)
            n++;
    ok(n === names.length, "for-in over the screen lists " + n + " of its " + names.length + " members");
    ok(Object.prototype.hasOwnProperty.call(o, "width") === false && o.width > 0 && o.height > 0, "the screen still answers its size");
}
