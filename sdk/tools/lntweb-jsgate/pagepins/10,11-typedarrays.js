/*
 * PROJECT:     LiberNT HTML document
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     JS gate pin of the typed arrays as Wine's documentmode reads them from the mode 10 on: a constructor
 *              leads to Function.prototype and its prototype to Object.prototype, which holds the members of IE,
 *              and a typed array still answers them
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
    var names = ["Int8Array", "Uint8Array", "Uint8ClampedArray", "Int16Array", "Uint16Array", "Int32Array", "Uint32Array", "Float32Array", "Float64Array"];
    var bad = "", i, ctor, proto, a, r;
    for (i = 0; i < names.length; i++) {
        ctor = window[names[i]];
        if (!ctor)
            continue;
        proto = ctor.prototype;
        if (Object.getPrototypeOf(ctor) !== Function.prototype || Object.getPrototypeOf(proto) !== Object.prototype)
            bad += " " + names[i];
    }
    ok(bad === "", "every typed array constructor leads to Function.prototype and its prototype to Object.prototype:" + bad);
    bad = "";
    for (i = 0; i < names.length; i++) {
        ctor = window[names[i]];
        if (ctor && own(ctor, "name"))
            bad += " name:" + names[i];
    }
    if (window.Uint8Array) {
        ctor = Uint8Array;
        proto = ctor.prototype;
        for (i = 0; i < ["fromBase64", "fromHex"].length; i++)
            if (own(ctor, ["fromBase64", "fromHex"][i]))
                bad += " " + ["fromBase64", "fromHex"][i];
        for (i = 0; i < ["setFromBase64", "setFromHex", "toBase64", "toHex"].length; i++)
            if (own(proto, ["setFromBase64", "setFromHex", "toBase64", "toHex"][i]))
                bad += " " + ["setFromBase64", "setFromHex", "toBase64", "toHex"][i];
    }
    ok(bad === "", "a typed array owns no member IE does not give it:" + bad);
    if (window.Int16Array) {
        ctor = Int16Array;
        proto = ctor.prototype;
        r = ["buffer", "byteLength", "byteOffset", "length", "set", "subarray"].map(function (k) { return own(proto, k); }).join(",");
        ok(r === "true,true,true,true,true,true", "the prototype of a typed array holds the members of IE: " + r);
        ok(own(ctor, "BYTES_PER_ELEMENT") && ctor.BYTES_PER_ELEMENT === 2 && own(proto, "constructor"), "the constructor keeps BYTES_PER_ELEMENT and the prototype its constructor");
        a = new Int16Array(4);
        a.set([3, 4]);
        r = [a.length, a.byteLength, a.byteOffset, a.buffer instanceof ArrayBuffer, a instanceof Int16Array, Object.prototype.toString.call(a)].join("|");
        ok(r === "4|8|0|true|true|[object Int16Array]", "a typed array answers its members: " + r);
        a = new Uint8Array([1, 2, 3, 4]).subarray(1, 3);
        ok(a.length === 2 && a[0] === 2 && a.byteOffset === 1, "subarray works: " + a + " " + a.byteOffset);
        a = new Float32Array(2);
        a[0] = 1.5;
        ok(a[0] === 1.5 && a.buffer.byteLength === 8, "a float array stores its values");
    }
}
