/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Web browser address, character set, title and generated page helpers
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "browser.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int Failures;

#define CHECK(Condition, ...)                                                                                          \
    do                                                                                                                 \
    {                                                                                                                  \
        if (!(Condition))                                                                                              \
        {                                                                                                              \
            fprintf(stderr, "%s:%d: ", __FILE__, __LINE__);                                                            \
            fprintf(stderr, __VA_ARGS__);                                                                              \
            fprintf(stderr, "\n");                                                                                     \
            Failures++;                                                                                                \
        }                                                                                                              \
    } while (0)

static void
Normalize(const char *Input, const char *Expected)
{
    char Url[256];
    int Ok = BrowserNormalizeUrl(Input, Url, sizeof(Url));

    if (Expected)
        CHECK(Ok && !strcmp(Url, Expected), "\"%s\" -> \"%s\" (%d), expected \"%s\"", Input, Url, Ok, Expected);
    else
        CHECK(!Ok, "\"%s\" should be refused, got \"%s\"", Input, Url);
}

static void
SearchWith(BROWSER_SEARCH Engine, const char *Input, const char *Expected)
{
    char Url[128];
    int Ok = BrowserSearchUrl(Engine, Input, Url, sizeof(Url));

    CHECK(!!Ok == !!Expected, "'%s' is %ssearched for", Input, Ok ? "" : "not ");
    if (Ok && Expected)
        CHECK(strcmp(Url, Expected) == 0, "'%s' searches at '%s', expected '%s'", Input, Url, Expected);
}

static void
Search(const char *Input, const char *Expected)
{
    SearchWith(BrowserSearchDuckDuckGo, Input, Expected);
}

static void
Styled(const char *Html, size_t Length, const char *Url, const char *Before, const char *After)
{
    size_t PageLength = 99;
    char *Page = BrowserSearchPage(Html, Length, Url, &PageLength);

    if (!Before)
    {
        CHECK(Page == NULL, "wrong page for %s\n", Url ? Url : "no address");
        CHECK(PageLength == 0, "wrong page for %s\n", Url ? Url : "no address");
    }
    else
    {
        CHECK(Page != NULL, "wrong page for %s\n", Url ? Url : "no address");
        if (Page)
        {
            CHECK(PageLength == strlen(Page), "wrong page for %s\n", Url ? Url : "no address");
            CHECK(PageLength > strlen(Before) + strlen(After), "wrong page for %s\n", Url ? Url : "no address");
            CHECK(!strncmp(Page, Before, strlen(Before)), "wrong page for %s\n", Url ? Url : "no address");
            CHECK(!strncmp(Page + strlen(Before), "<style>", 7), "wrong page for %s\n", Url ? Url : "no address");
            CHECK(!strcmp(Page + PageLength - strlen(After), After), "wrong page for %s\n", Url ? Url : "no address");
            CHECK(!strncmp(Page + PageLength - strlen(After) - 8, "</style>", 8), "wrong page for %s\n",
                  Url ? Url : "no address");
        }
    }
    free(Page);
}

static void
TestSearchPage(void)
{
    static const char Html[] = "<html><head><title>a</title></HEAD><body>b</body></html>";
    static const char Engine[] = "https://html.duckduckgo.com/html/?q=a";

    Styled(Html, sizeof(Html) - 1, Engine, "<html><head><title>a</title>", "</HEAD><body>b</body></html>");
    Styled("</head>", 7, Engine, "", "</head>");
    Styled("</head>", 6, Engine, NULL, NULL);
    Styled("", 0, Engine, NULL, NULL);
    Styled("<body>b</body>", 14, Engine, NULL, NULL);
    Styled(NULL, 0, Engine, NULL, NULL);
    Styled(Html, sizeof(Html) - 1, NULL, NULL, NULL);
    Styled(Html, sizeof(Html) - 1, "https://example.com/", NULL, NULL);
    Styled(Html, sizeof(Html) - 1, "https://html.duckduckgo.com.example.com/", NULL, NULL);
    Styled(Html, sizeof(Html) - 1, "http://html.duckduckgo.com/html/", NULL, NULL);
}

static void
TestSearch(void)
{
    char Long[256], Exact[40];

    SearchWith(BrowserSearchGoogle, "two words", "https://www.google.com/search?q=two+words");
    SearchWith(BrowserSearchGoogle, "c++ & c#", "https://www.google.com/search?q=c%2B%2B+%26+c%23");
    SearchWith(BrowserSearchGoogle, "?example.com", "https://www.google.com/search?q=example.com");
    SearchWith(BrowserSearchGoogle, "example.com", NULL);
    SearchWith(BrowserSearchGoogle, "", NULL);
    SearchWith((BROWSER_SEARCH)0, "a", "https://www.google.com/search?q=a");
    SearchWith((BROWSER_SEARCH)2, "a", "https://www.google.com/search?q=a");
    SearchWith((BROWSER_SEARCH)-1, "a", "https://www.google.com/search?q=a");
    CHECK(!BrowserSearchUrl(BrowserSearchGoogle, "abcdef", Exact, 35) && !Exact[0], "a cut address was returned");
    CHECK(BrowserSearchUrl(BrowserSearchGoogle, "abc", Exact, sizeof(Exact)), "a fitting address was refused");
    Search("two words", "https://html.duckduckgo.com/html/?q=two+words");
    Search("  weather ", "https://html.duckduckgo.com/html/?q=weather");
    Search("c++ & c#: 100%?", "https://html.duckduckgo.com/html/?q=c%2B%2B+%26+c%23%3A+100%25%3F");
    Search("caf\xC3\xA9 a-b_c.d~e", "https://html.duckduckgo.com/html/?q=caf%C3%A9+a-b_c.d~e");
    Search("site:example.com cats", "https://html.duckduckgo.com/html/?q=site%3Aexample.com+cats");
    Search("?example.com", "https://html.duckduckgo.com/html/?q=example.com");
    Search("what is example.com", "https://html.duckduckgo.com/html/?q=what+is+example.com");
    Search("", NULL);
    Search("  ", NULL);
    Search("?", NULL);
    Search("? ", NULL);
    Search("example.com", NULL);
    Search("example.com/a", NULL);
    Search("intranet/", NULL);
    Search("localhost", NULL);
    Search("LOCALHOST", NULL);
    Search("localhost:8080", NULL);
    Search("server:8080", NULL);
    Search("[::1]", NULL);
    Search("about:blank", NULL);
    Search("http://a b", NULL);
    Search("https://example.com/a b", NULL);
    Search("file:///C:/a b.html", NULL);
    Search("view-source:C:\\a b.html", NULL);
    Search("C:\\Program Files\\a.html", NULL);
    Search("\\\\server\\a b.htm", NULL);
    Search("/relative path", NULL);
    Search("javascript:alert('a b')", NULL);
    Search("VBScript:MsgBox 1", NULL);
    Search("data:text/html,a b", NULL);
    Search("mailto:guest@example.com?subject=a b", NULL);
    memset(Long, 'a', sizeof(Long) - 1);
    Long[sizeof(Long) - 1] = 0;
    Search(Long, NULL);
}

static void
TestNormalize(void)
{
    char Small[12];

    Normalize("example.com", "http://example.com/");
    Normalize("  https://a.example/path?q=1  ", "https://a.example/path?q=1");
    Normalize("example.com?q=1", "http://example.com/?q=1");
    Normalize("http://example.com#top", "http://example.com/#top");
    Normalize("HTTP://X.ORG", "HTTP://X.ORG/");
    Normalize("localhost:8080", "http://localhost:8080/");
    Normalize("localhost:8080/admin", "http://localhost:8080/admin");
    Normalize("10.0.2.100/login", "http://10.0.2.100/login");
    Normalize("about:blank", "about:blank");
    Normalize("ABOUT:BLANK", "about:blank");
    Normalize("", NULL);
    Normalize("   ", NULL);
    Normalize("two words", NULL);
    Normalize("mailto:guest@example.com", NULL);
    Normalize("file:///C:/Windows/win.ini", "file:///C:/Windows/win.ini");
    Normalize("FILE:///c:/x.html", "file:///c:/x.html");
    Normalize("file://server/share/x.htm", "file://server/share/x.htm");
    Normalize("file:", NULL);
    Normalize("file://", NULL);
    Normalize("file:///", NULL);
    Normalize("javascript:alert(1)", NULL);
    Normalize("C:\\Windows", "file:///C:/Windows");
    Normalize("C:\\amdjob\\assoc\\t.html", "file:///C:/amdjob/assoc/t.html");
    Normalize("c:/Users/a.htm", "file:///c:/Users/a.htm");
    Normalize("C:\\Program Files\\a#b%c.html", "file:///C:/Program%20Files/a%23b%25c.html");
    Normalize("C:\\r\xC3\xA9sum\xC3\xA9.html", "file:///C:/r%C3%A9sum%C3%A9.html");
    Normalize("\\\\server\\share\\x.htm", "file://server/share/x.htm");
    Normalize("\\\\?\\C:\\x.html", NULL);
    Normalize("\\\\.\\pipe\\x", NULL);
    Normalize("\\\\", NULL);
    Normalize("C:", NULL);
    Normalize("C:relative.html", NULL);
    Normalize("C:\\a\tb.html", NULL);
    Normalize("view-source:C:\\x.html", "view-source:file:///C:/x.html");
    Normalize("http://", NULL);
    Normalize("https:///path", NULL);
    Normalize("/relative", NULL);
    Normalize("view-source:example.com", "view-source:http://example.com/");
    Normalize("VIEW-SOURCE:https://a.example/x", "view-source:https://a.example/x");
    Normalize("view-source:view-source:example.com", NULL);
    Normalize("view-source:about:blank", NULL);
    Normalize("view-source:", NULL);
    CHECK(!BrowserNormalizeUrl("example.com/long", Small, sizeof(Small)), "too long for the buffer");
}

static void
TestContent(void)
{
    CHECK(BrowserContentKind("text/html; charset=utf-8") == BrowserContentHtml, "html with parameters");
    CHECK(BrowserContentKind("  Application/XHTML+XML ") == BrowserContentHtml, "xhtml");
    CHECK(BrowserContentKind("") == BrowserContentHtml && BrowserContentKind(NULL) == BrowserContentHtml,
          "no type is shown as a page");
    CHECK(BrowserContentKind("TEXT/PLAIN") == BrowserContentText, "plain text");
    CHECK(BrowserContentKind("application/json") == BrowserContentText, "json");
    CHECK(BrowserContentKind("image/png") == BrowserContentImage, "png");
    CHECK(BrowserContentKind("image/svg+xml") == BrowserContentImage, "svg");
    CHECK(BrowserContentKind("image/webp") == BrowserContentDownload, "webp is not decoded, so it is saved");
    CHECK(BrowserContentKind("application/zip") == BrowserContentDownload, "zip");
    CHECK(BrowserContentKind("application/octet-stream") == BrowserContentDownload, "binary");
}

static void
TestCharset(void)
{
    static const char Meta[] = "<html><head><meta charset=\"windows-1252\"><title>x</title>";
    static const char HttpEquiv[] = "<head><meta http-equiv=\"Content-Type\" content=\"text/html; charset=shift_jis\">";
    static const char Bom[] = "\xEF\xBB\xBF<html>";
    char Charset[32];

    CHECK(BrowserCharset("text/html; charset=ISO-8859-1", Meta, sizeof(Meta) - 1, Charset, sizeof(Charset)) &&
              !strcmp(Charset, "ISO-8859-1"),
          "the header wins: %s", Charset);
    CHECK(BrowserCharset("text/html; charset=\"utf-8\"", NULL, 0, Charset, sizeof(Charset)) && !strcmp(Charset, "utf-8"),
          "quoted header value: %s", Charset);
    CHECK(BrowserCharset("text/html", Meta, sizeof(Meta) - 1, Charset, sizeof(Charset)) &&
              !strcmp(Charset, "windows-1252"),
          "meta charset: %s", Charset);
    CHECK(BrowserCharset(NULL, HttpEquiv, sizeof(HttpEquiv) - 1, Charset, sizeof(Charset)) &&
              !strcmp(Charset, "shift_jis"),
          "meta http-equiv: %s", Charset);
    CHECK(BrowserCharset(NULL, Bom, sizeof(Bom) - 1, Charset, sizeof(Charset)) && !strcmp(Charset, "utf-8"),
          "byte order mark: %s", Charset);
    CHECK(!BrowserCharset("text/html", "<p>none</p>", 11, Charset, sizeof(Charset)) && !Charset[0], "no charset");

    CHECK(BrowserCodePage("ISO-8859-1") == 1252, "latin 1 is decoded as windows-1252, like browsers");
    CHECK(BrowserCodePage("us-ascii") == 1252, "ascii");
    CHECK(BrowserCodePage("windows-1251") == 1251, "cyrillic");
    CHECK(BrowserCodePage("iso-8859-2") == 28592, "latin 2");
    CHECK(BrowserCodePage("ISO-8859-15") == 28605, "latin 9");
    CHECK(BrowserCodePage("Shift_JIS") == 932, "shift jis");
    CHECK(BrowserCodePage("gb18030") == 54936, "gb18030");
    CHECK(BrowserCodePage("utf-8") == 0 && BrowserCodePage("UTF8") == 0, "utf-8 needs no conversion");
    CHECK(BrowserCodePage("x-unknown") == 0 && BrowserCodePage(NULL) == 0, "unknown names are read as utf-8");
    CHECK(BrowserCodePage("windows-1259") == 0 && BrowserCodePage("iso-8859-1x") == 0, "near misses");
}

static void
TestTitle(void)
{
    static const char Page[] = "<html><head><TITLE lang=\"en\">\n  Hotel &amp; Spa\t&lt;Guest&gt;  </title></head>";
    static const char Numeric[] = "<title>Caf&#233; &#x1F600;</title>";
    static const char Wide[] = "<title>\xC3\xA9\xC3\xA9\xC3\xA9</title>";
    char Title[64], Small[4];

    CHECK(BrowserTitle(Page, sizeof(Page) - 1, Title, sizeof(Title)) && !strcmp(Title, "Hotel & Spa <Guest>"),
          "entities and spaces: \"%s\"", Title);
    CHECK(BrowserTitle(Numeric, sizeof(Numeric) - 1, Title, sizeof(Title)) &&
              !strcmp(Title, "Caf\xC3\xA9 \xF0\x9F\x98\x80"),
          "numeric references: \"%s\"", Title);
    CHECK(BrowserTitle(Wide, sizeof(Wide) - 1, Small, sizeof(Small)) == 2 && !strcmp(Small, "\xC3\xA9"),
          "truncation keeps whole characters: %zu", strlen(Small));
    CHECK(!BrowserTitle("<p>no title</p>", 15, Title, sizeof(Title)) && !Title[0], "no title");
    CHECK(!BrowserTitle("<title>open", 11, Title, sizeof(Title)), "unterminated title");
}

static void
TestFileName(void)
{
    char Name[64];

    BrowserFileName("attachment; filename=\"report 1.pdf\"", "https://x.example/get?id=1", Name, sizeof(Name));
    CHECK(!strcmp(Name, "report 1.pdf"), "quoted name: %s", Name);
    BrowserFileName("attachment; filename*=UTF-8''r%C3%A9sum%C3%A9.pdf", NULL, Name, sizeof(Name));
    CHECK(!strcmp(Name, "r\xC3\xA9sum\xC3\xA9.pdf"), "extended name: %s", Name);
    BrowserFileName(NULL, "https://x.example/dl/setup%20v2.exe?token=1#part", Name, sizeof(Name));
    CHECK(!strcmp(Name, "setup v2.exe"), "name from the address: %s", Name);
    BrowserFileName("", "https://x.example/", Name, sizeof(Name));
    CHECK(!strcmp(Name, "download"), "no name: %s", Name);
    BrowserFileName("attachment; filename=\"../../evil:name.exe\"", NULL, Name, sizeof(Name));
    CHECK(!strcmp(Name, ".._.._evil_name.exe"), "path characters are replaced: %s", Name);
    BrowserFileName("attachment; filename=notes.txt. ", NULL, Name, sizeof(Name));
    CHECK(!strcmp(Name, "notes.txt"), "trailing dots: %s", Name);

    BrowserSuggestedName("My notes.txt", "https://x.example/a.bin", Name, sizeof(Name));
    CHECK(!strcmp(Name, "My notes.txt"), "suggested name: %s", Name);
    BrowserSuggestedName("..\\..\\a/b:c.exe", "https://x.example/a.bin", Name, sizeof(Name));
    CHECK(!strcmp(Name, ".._.._a_b_c.exe"), "path characters in a suggested name: %s", Name);
    BrowserSuggestedName(" . ", "https://x.example/a.bin", Name, sizeof(Name));
    CHECK(!strcmp(Name, "a.bin"), "an unusable suggested name gives the one of the address: %s", Name);
    BrowserSuggestedName(NULL, "https://x.example/a.bin", Name, sizeof(Name));
    CHECK(!strcmp(Name, "a.bin"), "no suggested name: %s", Name);
    BrowserSuggestedName("abc\xC3\xA9", "https://x.example/a.bin", Name, 5);
    CHECK(!strcmp(Name, "abc"), "a long suggested name is cut between characters: %s", Name);
}

static void
TestPages(void)
{
    size_t Length = 0;
    char *Page = BrowserTextPage("<b>&\"", 5, &Length);

    CHECK(Page && strstr(Page, "&lt;b&gt;&amp;&quot;") && Length == strlen(Page), "text is escaped");
    free(Page);
    Page = BrowserImagePage("https://x.example/a\"b.png", &Length);
    CHECK(Page && strstr(Page, "src=\"https://x.example/a&quot;b.png\"") && Length == strlen(Page), "image address");
    free(Page);
    Page = BrowserMessagePage("Could not open", "http://x/<script>", &Length);
    CHECK(Page && strstr(Page, ">Could not open<") && strstr(Page, "http://x/&lt;script&gt;") && Length == strlen(Page),
          "message page");
    free(Page);
}

static void
FilePath(const char *Url, const char *Expected)
{
    char Path[256];
    int Ok = BrowserFilePath(Url, Path, sizeof(Path));

    if (Expected)
        CHECK(Ok && !strcmp(Path, Expected), "\"%s\" -> \"%s\" (%d), expected \"%s\"", Url, Path, Ok, Expected);
    else
        CHECK(!Ok, "\"%s\" should be refused, got \"%s\"", Url, Path);
}

static void
TestLocalFiles(void)
{
    char Small[8];

    FilePath("file:///C:/amdjob/assoc/t.html", "C:\\amdjob\\assoc\\t.html");
    FilePath("FILE:///c:/Program%20Files/a%23b%25c.html", "c:\\Program Files\\a#b%c.html");
    FilePath("file:///C:/r%C3%A9sum%c3%a9.html", "C:\\r\xC3\xA9sum\xC3\xA9.html");
    FilePath("file:///C:/x.html#top", "C:\\x.html");
    FilePath("file:///C:/x.html?q=1", "C:\\x.html");
    FilePath("file://localhost/C:/x.html", "C:\\x.html");
    FilePath("file://server/share/x.htm", "\\\\server\\share\\x.htm");
    FilePath("file:///C:/a%00b.html", NULL);
    FilePath("file:///C:/a%2.html", NULL);
    FilePath("file:///C:/a%zz.html", NULL);
    FilePath("file:///relative/x.html", NULL);
    FilePath("file:///", NULL);
    FilePath("file://", NULL);
    FilePath("http://example.com/x.html", NULL);
    FilePath("view-source:file:///C:/x.html", NULL);
    FilePath(NULL, NULL);
    CHECK(!BrowserFilePath("file:///C:/long/path.html", Small, sizeof(Small)), "too long for the buffer");

    CHECK(!strcmp(BrowserFileType("C:\\x\\t.html"), "text/html"), "html");
    CHECK(!strcmp(BrowserFileType("C:\\x\\T.HTM"), "text/html"), "htm in capitals");
    CHECK(!strcmp(BrowserFileType("C:\\x\\a.xhtml"), "application/xhtml+xml"), "xhtml");
    CHECK(!strcmp(BrowserFileType("C:\\x\\notes.txt"), "text/plain"), "text");
    CHECK(!strcmp(BrowserFileType("C:\\x\\data.json"), "application/json"), "json");
    CHECK(!strcmp(BrowserFileType("C:\\x\\style.css"), "text/css"), "css");
    CHECK(!strcmp(BrowserFileType("C:\\x\\pic.png"), "image/png"), "png");
    CHECK(!strcmp(BrowserFileType("C:\\x\\pic.JPG"), "image/jpeg"), "jpg in capitals");
    CHECK(!strcmp(BrowserFileType("C:\\x\\pic.jpeg"), "image/jpeg"), "jpeg");
    CHECK(!strcmp(BrowserFileType("C:\\x\\logo.svg"), "image/svg+xml"), "svg");
    CHECK(!strcmp(BrowserFileType("C:\\x\\setup.exe"), "application/octet-stream"), "binary");
    CHECK(!strcmp(BrowserFileType("C:\\x.d\\noext"), "application/octet-stream"),
          "an extension is only taken from the file name");
    CHECK(!strcmp(BrowserFileType(""), "application/octet-stream"), "empty");
    CHECK(BrowserContentKind(BrowserFileType("C:\\x\\t.html")) == BrowserContentHtml, "a local page is shown");

    CHECK(BrowserAllowedTarget("https://a.example/", "http://b.example/x"), "the web reaches the web");
    CHECK(BrowserAllowedTarget("file:///C:/x/t.html", "https://a.example/"), "a local page reaches the web");
    CHECK(BrowserAllowedTarget("file:///C:/x/t.html", "file:///C:/x/b.png"), "a local page reaches local files");
    CHECK(!BrowserAllowedTarget("https://a.example/", "file:///C:/Windows/win.ini"),
          "a web page does not reach local files");
    CHECK(!BrowserAllowedTarget("about:blank", "file:///C:/Windows/win.ini"), "a blank page does not reach local files");
    CHECK(!BrowserAllowedTarget("file:///C:/x/t.html", "javascript:alert(1)"), "scripts are not targets");
    CHECK(!BrowserAllowedTarget("file:///C:/x/t.html", "mailto:a@example.com"), "mail is not a target");
    CHECK(!BrowserAllowedTarget(NULL, "file:///C:/x"), "no page");
    CHECK(!BrowserAllowedTarget("file:///C:/x", NULL), "no target");
}

static void
CommandLine(const char *Tail, const char *Expected)
{
    char Address[256];
    int Ok = BrowserCommandLineAddress(Tail, Address, sizeof(Address));

    if (Expected)
        CHECK(Ok && !strcmp(Address, Expected), "[%s] -> [%s] (%d), expected [%s]", Tail, Address, Ok, Expected);
    else
        CHECK(!Ok, "[%s] should give no address, got [%s]", Tail, Address);
}

static void
TestCommandLine(void)
{
    char Small[8];

    CommandLine("C:\\amdjob\\local site\\index.html", "C:\\amdjob\\local site\\index.html");
    CommandLine("\"C:\\a b\\c.html\"", "C:\\a b\\c.html");
    CommandLine("  \"C:\\a b\\c.html\"  ", "C:\\a b\\c.html");
    CommandLine("http://example.com/", "http://example.com/");
    CommandLine("-nohome http://example.com/", "http://example.com/");
    CommandLine("-k -private \"C:\\a b.html\"", "C:\\a b.html");
    CommandLine("/new C:\\x y.html", "C:\\x y.html");
    CommandLine("C:\\x y.html  ", "C:\\x y.html");
    CommandLine("", NULL);
    CommandLine("   ", NULL);
    CommandLine("-private", NULL);
    CommandLine("\"\"", NULL);
    CommandLine(NULL, NULL);
    CHECK(!BrowserCommandLineAddress("C:\\long\\path.html", Small, sizeof(Small)), "too long for the buffer");
}

static void
Numbered(const char *Name, unsigned Number, const char *Wanted)
{
    char Result[64];

    CHECK(BrowserNumberedName(Name, Number, Result, sizeof(Result)) && !strcmp(Result, Wanted), "%s %u gives %s", Name,
          Number, Result);
}

static void
TestDownloads(void)
{
    char Small[12];

    Numbered("setup.exe", 0, "setup.exe");
    Numbered("setup.exe", 1, "setup (1).exe");
    Numbered("setup.exe", 12, "setup (12).exe");
    Numbered("source.tar.gz", 1, "source (1).tar.gz");
    Numbered("my.notes.txt", 2, "my.notes (2).txt");
    Numbered("README", 1, "README (1)");
    Numbered(".profile", 1, ".profile (1)");
    CHECK(BrowserNumberedName("setup.exe", 0, Small, sizeof(Small)), "the name fits");
    CHECK(!BrowserNumberedName("setup.exe", 1, Small, sizeof(Small)), "too long for the buffer");
    CHECK(BrowserDownloadPercent(0, 0) == -1, "no size, no percentage");
    CHECK(BrowserDownloadPercent(0, 200) == 0, "nothing yet");
    CHECK(BrowserDownloadPercent(199, 200) == 99, "not complete before the end");
    CHECK(BrowserDownloadPercent(200, 200) == 100, "complete");
    CHECK(BrowserDownloadPercent(201, 200) == -1, "a wrong size gives no percentage");
    CHECK(BrowserDownloadPercent(5000000000000000ULL, 10000000000000000ULL) == 50, "large files");
    CHECK(BrowserDownloadComplete(200, 200) && BrowserDownloadComplete(300, 200) && BrowserDownloadComplete(5, 0),
          "complete files");
    CHECK(!BrowserDownloadComplete(199, 200) && !BrowserDownloadComplete(0, 1), "the connection was cut off");
}

static void
BookmarkFile(const char *Title, const char *Url, const char *Expected)
{
    char Name[200];

    CHECK(BrowserBookmarkFile(Title, Url, Name, sizeof(Name)) && !strcmp(Name, Expected), "\"%s\" gives \"%s\", not \"%s\"",
          Title, Name, Expected);
}

static void
ShortcutUrl(const char *Text, const char *Expected)
{
    char Url[200] = "";
    int Found = BrowserShortcutUrl(Text, strlen(Text), Url, sizeof(Url));

    CHECK(Found == (Expected != NULL) && (!Expected || !strcmp(Url, Expected)), "read %d \"%s\" from \"%s\"", Found, Url, Text);
}

static void
TestBookmarks(void)
{
    char Long[400], Name[200], Text[200], Url[100];

    BookmarkFile("ReactOS", "https://reactos.org/", "ReactOS.url");
    BookmarkFile("Node.js", "https://nodejs.org/", "Node.js.url");
    BookmarkFile("What is AC/DC?", "https://example.com/", "What is AC_DC_.url");
    BookmarkFile("  spaces and dots... ", "https://example.com/", "spaces and dots.url");
    BookmarkFile("", "https://www.example.com/a/b?c", "www.example.com.url");
    BookmarkFile("...", "http://user@example.com:8080/", "example.com.url");
    BookmarkFile(NULL, "file:///C:/page.html", "Bookmark.url");
    memset(Long, 'a', sizeof(Long) - 1);
    Long[sizeof(Long) - 1] = 0;
    memcpy(Long + 119, "\xC3\xA9", 2);
    CHECK(BrowserBookmarkFile(Long, "https://example.com/", Name, sizeof(Name)) && strlen(Name) == 123 &&
              !strcmp(Name + 118, "a.url"),
          "a long title is cut between characters: %s", Name);
    CHECK(!BrowserBookmarkFile("title", "https://example.com/", Name, 9), "too long for the buffer");

    CHECK(BrowserShortcutText("https://example.com/a?b=c%20d", Text, sizeof(Text)) &&
              !strcmp(Text, "[InternetShortcut]\r\nURL=https://example.com/a?b=c%20d\r\n"),
          "wrote %s", Text);
    CHECK(BrowserShortcutText("https://example.com/\xC3\xA9\r\nURL=x", Text, sizeof(Text)) &&
              !strcmp(Text, "[InternetShortcut]\r\nURL=https://example.com/%C3%A9%0D%0AURL=x\r\n"),
          "wrote %s", Text);
    CHECK(!BrowserShortcutText("https://example.com/", Text, 30), "too long for the buffer");
    CHECK(BrowserShortcutText("https://name:p@ss@example.com:8080/a@b?c@d", Text, sizeof(Text)) &&
              !strcmp(Text, "[InternetShortcut]\r\nURL=https://example.com:8080/a@b?c@d\r\n"),
          "the login was kept: %s", Text);
    CHECK(BrowserShortcutText("https://example.com/", Text, sizeof(Text)) &&
              BrowserShortcutUrl(Text, strlen(Text), Url, sizeof(Url)) && !strcmp(Url, "https://example.com/"),
          "read back %s", Url);

    ShortcutUrl("[InternetShortcut]\r\nURL=https://a.example/\r\n", "https://a.example/");
    ShortcutUrl("[DEFAULT]\r\nBASEURL=https://b.example/\r\nURL=no\r\n[internetshortcut]\nIconIndex=0\n url = https://a.example/ \n",
                "https://a.example/");
    ShortcutUrl("[InternetShortcut]\nURL=https://a.example/", "https://a.example/");
    ShortcutUrl("[InternetShortcut]\nURL=\n", NULL);
    ShortcutUrl("URL=https://a.example/", NULL);
    ShortcutUrl("[InternetShortcut]\n[Other]\nURL=https://a.example/", NULL);
    ShortcutUrl("", NULL);
}

int
main(void)
{
    TestNormalize();
    TestSearch();
    TestSearchPage();
    TestContent();
    TestCharset();
    TestTitle();
    TestFileName();
    TestPages();
    TestLocalFiles();
    TestCommandLine();
    TestDownloads();
    TestBookmarks();
    printf("iexplore.browser: %d failures\n", Failures);
    return Failures ? 1 : 0;
}
