/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Web view host test of web addresses, with the results of the WHATWG URL standard
 * COPYRIGHT:   Copyright 2026 Sabaoon Ullah <165472223+sabaoongfx@users.noreply.github.com>
 */

#include "webaddress.h"

#include <cstdio>

int
main()
{
    static const char Page[] = "https://portal.example/dir/page?x=1/2#y";
    static const struct { const char *Reference, *Expected; } Cases[] =
    {
        { "/a.css", "https://portal.example/a.css" },
        { "a.css", "https://portal.example/dir/a.css" },
        { "./a.css", "https://portal.example/dir/a.css" },
        { "../a.css", "https://portal.example/a.css" },
        { "../../../a.css", "https://portal.example/a.css" },
        { "x/../y.css", "https://portal.example/dir/y.css" },
        { "x/./y.css", "https://portal.example/dir/x/y.css" },
        { "x/..", "https://portal.example/dir/" },
        { "x/.", "https://portal.example/dir/x/" },
        { ".", "https://portal.example/dir/" },
        { "..", "https://portal.example/" },
        { "", "https://portal.example/dir/page?x=1/2" },
        { "//cdn.example/b.css", "https://cdn.example/b.css" },
        { "https://cdn.example/c.css?v=1&w=2", "https://cdn.example/c.css?v=1&w=2" },
        { "a.css?v=1/../2", "https://portal.example/dir/a.css?v=1/../2" },
        { "https://CDN.Example/D.css", "https://cdn.example/D.css" },
        { "HTTPS://cdn.example/a.css", "https://cdn.example/a.css" },
        { "a b.css", "https://portal.example/dir/a%20b.css" },
        { "https://cdn.example", "https://cdn.example/" },
        { "https://cdn.example?v=1", "https://cdn.example/?v=1" },
        { "https://cdn.example#top", "https://cdn.example/#top" },
        { "?css=1", "https://portal.example/dir/page?css=1" },
        { "#part", "https://portal.example/dir/page?x=1/2#part" },
        { "a.css#f", "https://portal.example/dir/a.css#f" },
        { "/\303\244.css", "https://portal.example/%C3%A4.css" },
        { "/a.css?q=\303\244 b", "https://portal.example/a.css?q=%C3%A4%20b" },
        { "https://cdn.example:443/a.css", "https://cdn.example/a.css" },
        { "https://cdn.example:8080/a.css", "https://cdn.example:8080/a.css" },
        { "http://cdn.example:80/a.css", "http://cdn.example/a.css" },
        { " /sp.css ", "https://portal.example/sp.css" },
        { "\n/a.css\t", "https://portal.example/a.css" },
        { "/a\n.css", "https://portal.example/a.css" },
        { "/a%20b.css", "https://portal.example/a%20b.css" },
        { "/%2e%2e/a.css", "https://portal.example/a.css" },
        { "/x/%2E%2e/a.css", "https://portal.example/a.css" },
        { "/x/%2e/a.css", "https://portal.example/x/a.css" },
        { "/a//b.css", "https://portal.example/a//b.css" },
        { "/a/../../b/", "https://portal.example/b/" },
        { "/a\"b<c>`{d}.css", "https://portal.example/a%22b%3Cc%3E%60%7Bd%7D.css" },
        { "/a'b.css?c'd\"<>", "https://portal.example/a'b.css?c%27d%22%3C%3E" },
        { "/a|b[c]^.css", "https://portal.example/a|b[c]%5E.css" },
        { "\\x\\a.css", "https://portal.example/x/a.css" },
        { "/x\\..\\a.css?b\\c", "https://portal.example/a.css?b\\c" },
        { "a:b.css", "" },
        { "https://user:pw@cdn.example/a.css", "https://user:pw@cdn.example/a.css" },
        { "https:/one.css", "https://portal.example/one.css" },
        { "https:one.css", "https://portal.example/dir/one.css" },
        { "///cdn.example/a.css", "https://cdn.example/a.css" },
        { "/a.css?", "https://portal.example/a.css?" },
        { "/a.css#", "https://portal.example/a.css#" },
        { "/x/..?q", "https://portal.example/?q" },
        { "/x/...", "https://portal.example/x/..." },
        { "mailto:a@b.example", "" },
        { "data:text/css,p{} q", "" },
        { "javascript:go('../x')", "" },
        { "file:///c:/x/../a.css", "" },
        { "ftp://f.example/x/../a", "" },
    };
    static const struct { const char *Base, *Reference, *Expected; } Bases[] =
    {
        { "http://portal.example", "a.css", "http://portal.example/a.css" },
        { "HTTP://Portal.example:80/x/../y/z", "a.css", "http://portal.example/y/a.css" },
        { "http://portal.example/a", "https:cdn.example/a.css", "https://cdn.example/a.css" },
        { "about:blank", "https://cdn.example/x/../a.css", "https://cdn.example/a.css" },
        { "about:blank", "a.css", "" },
        { "", "a.css", "" },
        { "file:///c:/page.htm", "a.css", "" },
        { "https:", "a.css", "" },
    };
    int Failures = 0;
    auto Check = [&Failures](const char *Base, const char *Reference, const char *Expected)
    {
        std::string Found = lntweb::WebAddress(Reference, Base);

        if (Found == Expected)
            return;
        printf("\"%s\" on %s: %s instead of %s\n", Reference, Base, Found.c_str(), Expected);
        Failures++;
    };

    for (const auto &Case : Cases)
        Check(Page, Case.Reference, Case.Expected);
    for (const auto &Case : Bases)
        Check(Case.Base, Case.Reference, Case.Expected);
    Failures += !lntweb::WebAddress(std::string("https://cdn.example\0.other/a.css", 32), Page).empty();
    printf("lntweb.address: %d failures\n", Failures);
    return Failures ? 1 : 0;
}
