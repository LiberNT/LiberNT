/*
 * PROJECT:     LiberNT HTML document
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     JS gate pin of crypto as measured on Windows 11 on 2026-12-13: no crypto on the window, msCrypto from
 *              the mode 11 on as a Crypto with getRandomValues and subtle, SubtleCrypto with its members as shape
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
    var mode = document.documentMode, names = ["decrypt", "deriveKey", "digest", "encrypt", "exportKey", "generateKey", "importKey", "sign", "unwrapKey", "verify", "wrapKey"];
    var i, missing = "", r, arr, thrown;
    ok(typeof window.crypto === "undefined", "there is no crypto on the window");
    if (mode < 11) {
        ok(typeof window.msCrypto === "undefined" && typeof Crypto === "undefined" && typeof SubtleCrypto === "undefined",
           "below the mode 11 msCrypto, Crypto and SubtleCrypto are undefined");
        return;
    }
    ok(typeof window.msCrypto === "object" && window.msCrypto !== null && Object.prototype.toString.call(window.msCrypto) === "[object Crypto]",
       "msCrypto is a Crypto: " + Object.prototype.toString.call(window.msCrypto));
    ok(own(Crypto.prototype, "getRandomValues") && own(Crypto.prototype, "subtle")
       && window.msCrypto.getRandomValues === Crypto.prototype.getRandomValues, "getRandomValues and subtle are members of Crypto.prototype");
    arr = new Uint8Array(4);
    r = window.msCrypto.getRandomValues(arr);
    ok(r === arr, "getRandomValues answers its argument");
    ok(Object.prototype.toString.call(window.msCrypto.subtle) === "[object SubtleCrypto]", "subtle is a SubtleCrypto: " + Object.prototype.toString.call(window.msCrypto.subtle));
    for (i = 0; i < names.length; i++)
        if (!own(SubtleCrypto.prototype, names[i]))
            missing += " " + names[i];
    ok(missing === "" && !own(SubtleCrypto.prototype, "deriveBits"), "the members of SubtleCrypto.prototype:" + missing);
    thrown = "";
    try {
        window.msCrypto.subtle.digest("SHA-256", arr);
    } catch (e) {
        thrown = String(e.number);
    }
    ok(thrown === String(0x80004001 | 0), "a member of subtle is shape only and answers E_NOTIMPL: " + thrown);
}
