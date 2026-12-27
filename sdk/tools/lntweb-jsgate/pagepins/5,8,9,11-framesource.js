/*
 * PROJECT:     LiberNT HTML document
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A frame follows an address and gives one window when it is used while the host still makes it (Wine's navigation.js nav_parent_test)
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
function run_tests() {
    var frame = document.createElement("iframe"), make = __lnt.frame, asked = [], early = null, first = true;

    __lnt.frame = function (id, url, reload) {
        asked.push(url.replace(/.*\//, "") + (reload ? " again" : ""));
        if (first) {
            first = false;
            frame.src = "second.html";
            early = frame.contentWindow;
        }
        return make.apply(this, arguments);
    };
    frame.src = "first.html";
    document.body.appendChild(frame);
    ok(frame.contentWindow !== null, "no window");
    ok(early === frame.contentWindow, "the window read while the frame was made is another one");
    ok(asked[asked.length - 1] === "second.html again", "the host was asked for " + asked.join());
    __lnt.frame = make;
}
