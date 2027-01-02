/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Only a whole scheme name selects one of the schemes that WinINet knows
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include <apitest.h>
#include <windef.h>
#include <winbase.h>
#include <wininet.h>
#include <strsafe.h>

static void CheckScheme(PCWSTR Url, INTERNET_SCHEME Scheme, INTERNET_PORT Port, PCWSTR Name, PCWSTR Host,
                        PCWSTR Path)
{
    WCHAR SchemeName[32] = L"", HostName[64] = L"", UrlPath[64] = L"";
    URL_COMPONENTSW Components = { sizeof(Components) };
    BOOL Ret;

    Components.lpszScheme = SchemeName;
    Components.dwSchemeLength = ARRAYSIZE(SchemeName);
    Components.lpszHostName = HostName;
    Components.dwHostNameLength = ARRAYSIZE(HostName);
    Components.lpszUrlPath = UrlPath;
    Components.dwUrlPathLength = ARRAYSIZE(UrlPath);
    SetLastError(0xdeadbeef);
    Ret = InternetCrackUrlW(Url, 0, 0, &Components);
    ok(Ret, "%ls: InternetCrackUrlW failed with %lu\n", Url, GetLastError());
    if (!Ret)
        return;
    ok(Components.nScheme == Scheme, "%ls: scheme %d, expected %d\n", Url, Components.nScheme, Scheme);
    ok(!wcscmp(SchemeName, Name), "%ls: scheme name %ls\n", Url, SchemeName);
    if (!Host)
        return;
    ok(Components.nPort == Port, "%ls: port %u, expected %u\n", Url, Components.nPort, Port);
    ok(!wcscmp(HostName, Host), "%ls: host %ls\n", Url, HostName);
    ok(!wcscmp(UrlPath, Path), "%ls: path %ls\n", Url, UrlPath);
}

static void CheckCreate(PCWSTR Scheme, PCWSTR Expected)
{
    URL_COMPONENTSW Components = { sizeof(Components) };
    WCHAR Url[64] = L"";
    DWORD Length = ARRAYSIZE(Url);
    BOOL Ret;

    Components.lpszScheme = (PWSTR)Scheme;
    Components.lpszHostName = (PWSTR)L"host";
    Components.lpszUrlPath = (PWSTR)L"/p";
    Components.nPort = INTERNET_DEFAULT_HTTP_PORT;
    Ret = InternetCreateUrlW(&Components, 0, Url, &Length);
    ok(Ret, "%ls: InternetCreateUrlW failed with %lu\n", Scheme, GetLastError());
    ok(!wcscmp(Url, Expected), "%ls: url %ls, expected %ls\n", Scheme, Url, Expected);
}

START_TEST(UrlScheme)
{
    static const PCWSTR Shortened[] =
    {
        L"f", L"fi", L"fil", L"FIL", L"filex", L"h", L"ht", L"htt", L"ft", L"g", L"gophe", L"ne", L"mail", L"sock",
        L"java", L"vb", L"re"
    };
    static const struct
    {
        PCWSTR Name;
        INTERNET_SCHEME Scheme;
        INTERNET_PORT Port;
    } Whole[] =
    {
        { L"ftp", INTERNET_SCHEME_FTP, INTERNET_DEFAULT_FTP_PORT },
        { L"gopher", INTERNET_SCHEME_GOPHER, 0 },
        { L"http", INTERNET_SCHEME_HTTP, INTERNET_DEFAULT_HTTP_PORT },
        { L"HtTp", INTERNET_SCHEME_HTTP, INTERNET_DEFAULT_HTTP_PORT },
        { L"https", INTERNET_SCHEME_HTTPS, INTERNET_DEFAULT_HTTPS_PORT },
        { L"news", INTERNET_SCHEME_NEWS, 0 },
        { L"res", INTERNET_SCHEME_RES, 0 },
    };
    static const struct
    {
        PCWSTR Url;
        PCWSTR Name;
        INTERNET_SCHEME Scheme;
    } Others[] =
    {
        { L"file://host/path", L"file", INTERNET_SCHEME_FILE },
        { L"FILE://host/path", L"FILE", INTERNET_SCHEME_FILE },
        { L"mailto:someone", L"mailto", INTERNET_SCHEME_MAILTO },
        { L"socks:someone", L"socks", INTERNET_SCHEME_SOCKS },
        { L"javascript:statement", L"javascript", INTERNET_SCHEME_JAVASCRIPT },
        { L"vbscript:statement", L"vbscript", INTERNET_SCHEME_VBSCRIPT },
    };
    URL_COMPONENTSA ComponentsA = { sizeof(ComponentsA) };
    WCHAR Url[64], Path[32] = L"";
    URL_COMPONENTSW Components = { sizeof(Components) };
    DWORD i;
    BOOL Ret;

    for (i = 0; i < ARRAYSIZE(Shortened); i++)
    {
        StringCchPrintfW(Url, ARRAYSIZE(Url), L"%s://host/path", Shortened[i]);
        CheckScheme(Url, INTERNET_SCHEME_UNKNOWN, 0, Shortened[i], L"host", L"/path");
        StringCchPrintfW(Url, ARRAYSIZE(Url), L"%s:opaque", Shortened[i]);
        CheckScheme(Url, INTERNET_SCHEME_UNKNOWN, 0, Shortened[i], L"", L"opaque");
    }
    for (i = 0; i < ARRAYSIZE(Whole); i++)
    {
        StringCchPrintfW(Url, ARRAYSIZE(Url), L"%s://host/path", Whole[i].Name);
        CheckScheme(Url, Whole[i].Scheme, Whole[i].Port, Whole[i].Name, L"host", L"/path");
    }
    for (i = 0; i < ARRAYSIZE(Others); i++)
        CheckScheme(Others[i].Url, Others[i].Scheme, 0, Others[i].Name, NULL, NULL);

    Components.lpszUrlPath = Path;
    Components.dwUrlPathLength = ARRAYSIZE(Path);
    Ret = InternetCrackUrlW(L"fil://host/a%20b", 0, ICU_DECODE, &Components);
    ok(Ret && Components.nScheme == INTERNET_SCHEME_UNKNOWN, "returned %d, scheme %d\n", Ret, Components.nScheme);
    ok(!wcscmp(Path, L"/a b"), "path %ls\n", Path);

    Ret = InternetCrackUrlA("fil://host/path", 0, 0, &ComponentsA);
    ok(Ret && ComponentsA.nScheme == INTERNET_SCHEME_UNKNOWN, "returned %d, scheme %d\n", Ret, ComponentsA.nScheme);

    CheckCreate(L"http", L"http://host/p");
    CheckCreate(L"htt", L"htt://host:80/p");
}
