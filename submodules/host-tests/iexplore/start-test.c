/*
 * PROJECT:     LiberNT host tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The start page of the web browser and its list of recently viewed sites
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "startpage.h"

static int Failures;

#define CHECK(Condition, ...) \
    do { \
        if (!(Condition)) { \
            Failures++; \
            printf("%s:%d: ", __FILE__, __LINE__); \
            printf(__VA_ARGS__); \
            printf("\n"); \
        } \
    } while (0)

static void
Listed(const char *Url, int Expected)
{
    CHECK(StartListed(Url) == Expected, "%s is %slisted", Url, Expected ? "not " : "");
}

static void
TestList(void)
{
    char *List = NULL, *Next, Url[64], Long[600];

    Listed("https://reactos.org/wiki/", 1);
    Listed("http://10.0.2.2:8124/c", 1);
    Listed("https://www.google.com/", 1);
    Listed("https://www.google.com/search?q=private", 0);
    Listed("https://www.google.com/sorry/index?continue=x", 0);
    Listed("https://html.duckduckgo.com/html/?q=private", 0);
    Listed("https://duckduckgo.com/", 1);
    Listed("https://duckduckgo.com/?q=private", 0);
    Listed("https://duckduckgo.com/?t=h_&q=private", 0);
    Listed("https://images.google.com/search?q=private", 0);
    Listed("https://www.google.co.uk/search?q=private", 0);
    Listed("https://www.bing.com/search?q=private&form=x", 0);
    Listed("https://www.bing.com/images/search?view=x&q=private", 0);
    Listed("https://www.youtube.com/results?search_query=private", 0);
    Listed("https://search.example/?query=private", 0);
    Listed("https://a.example/#q=private", 0);
    Listed("https://a.example/research?page=2&seq=1", 1);
    Listed("https://a.example/search", 1);
    Listed("file:///C:/secret.html", 0);
    Listed("about:blank", 0);
    Listed("https:///", 0);

    List = StartAdd("", "https://a.example/one", "A\tone\n");
    CHECK(List && !strcmp(List, "https://a.example/one\tA one \n"), "first: %s", List);
    Next = StartAdd(List, "https://b.example/", "");
    CHECK(Next && !strcmp(Next, "https://b.example/\t\nhttps://a.example/one\tA one \n"), "newest first: %s", Next);
    free(List);
    List = StartAdd(Next, "https://www.A.example/two", "A two");
    CHECK(List && !strcmp(List, "https://www.A.example/two\tA two\nhttps://b.example/\t\n"), "one for each site: %s", List);
    free(Next);
    Next = StartRemove(List, "https://a.example/two");
    CHECK(Next && !strcmp(Next, "https://b.example/\t\n"), "removed: %s", Next);
    free(List);
    List = StartRemove(Next, "https://b.example/");
    CHECK(List && !List[0], "empty: %s", List);
    free(Next);
    for (int Index = 0; Index < START_SITES + 3; Index++)
    {
        snprintf(Url, sizeof(Url), "https://s%d.example/", Index);
        Next = StartAdd(List, Url, "t");
        free(List);
        List = Next;
    }
    CHECK(List && !strncmp(List, "https://s10.example/\t", 21) && strstr(List, "//s3.") && !strstr(List, "//s2."), "the last eight: %s", List);
    free(List);
    CHECK(!StartAdd("", "https://www.google.com/search?q=x", "x"), "a search was added");
    List = StartAdd("", "https://name:secret@a.example/one?at=x@y", "A");
    CHECK(List && !strcmp(List, "https://a.example/one?at=x@y\tA\n"), "a login was kept: %s", List);
    free(List);

    memset(Long, 'a', sizeof(Long) - 1);
    Long[sizeof(Long) - 1] = 0;
    memcpy(Long + START_TITLE_LENGTH - 2, "\xC3\xA9", 2);
    List = StartAdd("no tab\n\thttps://x.example/\nhttps://ok.example/\tok", "https://a.example/", Long);
    CHECK(List && strlen(List) == 18 + 1 + START_TITLE_LENGTH - 2 + 1 + 19 + 1 + 2 + 1, "cut between characters, bad lines dropped: %s", List);
    free(List);
}

static void
Query(const char *Url, const char *Expected)
{
    char Text[32] = "";
    int Found = StartQuery(Url, Text, sizeof(Text));

    CHECK(Found == (Expected != NULL) && (!Expected || !strcmp(Text, Expected)), "%s gives %d %s", Url, Found, Text);
}

static void
IconLink(const char *Html, const char *Expected)
{
    char Href[64] = "";
    int Found = StartIconLink(Html, strlen(Html), Href, sizeof(Href));

    CHECK(Found == (Expected != NULL) && (!Expected || !strcmp(Href, Expected)), "%s gives %d %s", Html, Found, Href);
}

static void
TestIcons(void)
{
    static const unsigned char Icons[] = {
        0, 0, 1, 0, 3, 0,
        16, 16, 0, 0, 1, 0, 32, 0, 1, 0, 0, 0, 54, 0, 0, 0,
        48, 48, 0, 0, 1, 0, 32, 0, 2, 0, 0, 0, 55, 0, 0, 0,
        0, 0, 0, 0, 1, 0, 32, 0, 3, 0, 0, 0, 57, 0, 0, 0,
        'a', 'b', 'b', 'c', 'c', 'c',
    };
    static const unsigned char Best[] = { 0, 0, 1, 0, 1, 0, 48, 48, 0, 0, 1, 0, 32, 0, 2, 0, 0, 0, 22, 0, 0, 0, 'b', 'b' };
    unsigned char *Icon;
    size_t Length = 0;
    char *Url;

    IconLink("<link rel=icon href=/a.png>", "/a.png");
    IconLink("<link href='x.css' rel='stylesheet'><LINK REL=\"Shortcut Icon\" HREF=\"a.ico?b=1&amp;c=2\"/>", "a.ico?b=1&c=2");
    IconLink("<link rel=icon sizes=16x16 href=16><link rel=icon sizes=48x48 href=48><link rel=icon sizes=192x192 href=192>", "48");
    IconLink("<link rel=icon sizes=192x192 href=192><link rel=icon sizes=32x32 href=32><link rel=icon href=0>", "32");
    IconLink("<link rel=icon href=16><link rel=apple-touch-icon href=180>", "180");
    IconLink("<link rel=mask-icon href=mask><link rel=icon><link rel=icon href=''>", NULL);
    IconLink("<link title='a>b' rel=icon href=a>", "a");
    IconLink("<body><link rel=icon href=a>", NULL);
    IconLink("<link rel=icon href=a", "a");
    IconLink("<link", NULL);
    IconLink("", NULL);

    Icon = StartIcon(Icons, sizeof(Icons), &Length);
    CHECK(Icon && Length == sizeof(Best) && !memcmp(Icon, Best, Length), "the 48 pixel icon, %d bytes", (int)Length);
    free(Icon);
    Icon = StartIcon(Icons, 56, &Length);
    CHECK(Icon && Length == 23 && Icon[6] == 16 && Icon[22] == 'a', "only the first icon is complete, %d bytes", (int)Length);
    free(Icon);
    Icon = StartIcon(Icons, 54, &Length);
    CHECK(!Icon, "no icon is complete");
    Icon = StartIcon((const unsigned char *)"\x89PNG", 4, &Length);
    CHECK(Icon && Length == 4 && !memcmp(Icon, "\x89PNG", 4), "other pictures stay as they are");
    free(Icon);
    CHECK(!StartIcon(Icons, 0, &Length), "nothing");
    Icon = StartIcon((const unsigned char *)"<?xml version='1.0'?><svg></svg>", 32, &Length);
    CHECK(Icon && Length == 32, "a drawing");
    free(Icon);
    CHECK(!StartIcon((const unsigned char *)"<!DOCTYPE html><p>Not found</p>", 31, &Length), "a page is not an icon");

    Url = StartDataUrl((const unsigned char *)"\0\xFFz", 3);
    CHECK(Url && !strcmp(Url, "data:;base64,AP96"), "%s", Url);
    free(Url);
    Url = StartDataUrl((const unsigned char *)"ab", 2);
    CHECK(Url && !strcmp(Url, "data:;base64,YWI="), "%s", Url);
    free(Url);
    Url = StartDataUrl((const unsigned char *)"abcd", 4);
    CHECK(Url && !strcmp(Url, "data:;base64,YWJjZA=="), "%s", Url);
    free(Url);
}

static void
TestPage(void)
{
    const START_TEXTS Texts = { "data:;base64,AA==", "Search \"here\"", "Recent", "data:;base64,WA==", "Remove" };
    char *Icons[START_SITES] = { NULL, "data:;base64,YQ==" };
    size_t Length = 0;
    char *Page;

    Page = StartHtml(&Texts, "https://www.a.example/?x=1&y=2\t<b>A</b>\nhttps://b.example/\t\n", Icons, &Length);
    CHECK(Page && Length == strlen(Page), "length %d", (int)Length);
    CHECK(Page && strstr(Page, "placeholder=\"Search &quot;here&quot;\""), "hint");
    CHECK(Page && strstr(Page, "href=\"https://www.a.example/?x=1&amp;y=2\"><span class=\"tile\">A</span><span class=\"name\">&lt;b&gt;A&lt;/b&gt;</span>"),
          "a site without an icon: %s", Page);
    CHECK(Page && strstr(Page, "<span class=\"tile\"><img src=\"data:;base64,YQ==\"></span><span class=\"name\">b.example</span>"),
          "a site without a title: %s", Page);
    CHECK(Page && strstr(Page, "title=\"Remove\" href=\"" START_REMOVE "https%3A%2F%2Fwww%2Ea%2Eexample%2F%3Fx%3D1%26y%3D2\"><img src=\"data:;base64,WA==\">"),
          "a delete button: %s", Page);
    free(Page);
    Page = StartHtml(&Texts, "", NULL, &Length);
    CHECK(Page && !strstr(Page, "<h2>") && !strstr(Page, START_REMOVE), "nothing to show");
    free(Page);
}

int
main(void)
{
    char Url[64] = "";

    TestList();
    Query("http://start.invalid/?q=reactos+wiki", "reactos wiki");
    Query("http://start.invalid/?q=a%2Bb%26c%C3%A9%zz&x=1", "a+b&c\xC3\xA9%zz");
    Query("http://start.invalid/?q=", NULL);
    Query("http://start.invalid/?q=a%00b", NULL);
    Query("http://start.invalid/?q=0123456789012345678901234567890123456789", NULL);
    Query("http://start.invalid/remove?u=a", NULL);
    Query("https://example.com/?q=a", NULL);
    CHECK(StartRemoval(START_REMOVE "https%3A%2F%2Fa%2Eexample%2F%3Fx%3D1%26y%3D2", Url, sizeof(Url)) &&
          !strcmp(Url, "https://a.example/?x=1&y=2"), "removal of %s", Url);
    CHECK(!StartRemoval("http://start.invalid/?q=a", Url, sizeof(Url)), "a search is not a removal");
    TestIcons();
    TestPage();
    printf("iexplore.start: %d failures\n", Failures);
    return Failures ? 1 : 0;
}
