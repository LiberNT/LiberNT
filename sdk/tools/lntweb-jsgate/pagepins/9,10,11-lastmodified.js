/*
 * PROJECT:     LiberNT HTML document
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     JS gate pin of document.lastModified without a header: the time the page was opened, not the time of the question
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
function run_tests() {
    var year = Date.prototype.getFullYear, times = [];
    Date.prototype.getFullYear = function () {
        times.push(this.getTime());
        return year.call(this);
    };
    document.lastModified;
    Date.prototype.getFullYear = year;
    ok(times.length === 1 && times[0] === performance.timing.navigationStart,
       "lastModified shows " + times.join() + " of a page opened at " + performance.timing.navigationStart);
}
