/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Whether the text of a page asks for scripting
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "pagescripts.h"

#include <cstdio>

int
main()
{
    static const struct { const char *Html; bool Scripts; } Pages[] = {
        { "", false },
        { "<p>text</p>", false },
        { "<script>x</script>", true },
        { "<SCRIPT src=a.js>", true },
        { "<svg><script/></svg>", true },
        { "<p>&lt;script>", false },
        { "<button onclick='go()'>", true },
        { "<button\nOnClick = go()>", true },
        { "<img src=\"a\"onerror=x>", true },
        { "<svg/onload=x>", true },
        { "<body class='a>b' onload=x>", true },
        { "<p>on click=1, onclick=2</p>", false },
        { "<p title='a onclick=1'>", false },
        { "<p title=\"it's onclick=1\">it's</p>", false },
        { "<p data-onclick=1 on=2 onclick>", false },
        { "<a href=\"javascript:go()\">", true },
        { "<a href=\" JavaScript:go()\">", true },
        { "<a href=javascript:go()>", true },
        { "<a title='x' href='/?a=javascript:b'>javascript:</a>", false },
        { "a < b onclick=1", false },
        { "<!-- <p onclick=1> <a href='javascript:x'> --><p>", false },
        { "<!-- it's --><p onclick=1>", true },
        { "<!-- open <p onclick=1>", false },
        { "</p onclick=1>", false },
        { "<style>a:before { content: '<'; } b { width: 1 }</style><p onclick=1>", true },
        { "<p onclick", false },
        { "<p title='open onclick=1", false },
        { "<", false },
    };
    int Failures = 0;

    for (const auto &Page : Pages)
    {
        if (lntweb::HasScripts(Page.Html) != Page.Scripts)
        {
            fprintf(stderr, "%s:%d: %s: expected %d\n", __FILE__, __LINE__, Page.Html, Page.Scripts);
            Failures++;
        }
    }
    printf("lntweb.pagescripts: %d failures\n", Failures);
    return Failures ? 1 : 0;
}
