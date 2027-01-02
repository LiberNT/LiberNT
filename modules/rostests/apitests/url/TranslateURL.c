/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test for TranslateURL
 * COPYRIGHT:   Copyright 2027 Piery Garot <piery@garot.net>
 */

#include <apitest.h>
#include <winuser.h>
#include <winreg.h>
#include <objbase.h>
#include <intshcut.h>
#include <strsafe.h>
#include <ndk/rtlfuncs.h>
#include <pseh/pseh2.h>

#define GUESS TRANSLATEURL_FL_GUESS_PROTOCOL
#define DEFAULT TRANSLATEURL_FL_USE_DEFAULT_PROTOCOL
#define SEARCH_KEY L"Software\\Microsoft\\Internet Explorer\\SearchScopes"
#define SEARCH_TERMS "{searchTerms}"

static HRESULT (WINAPI *s_TranslateA)(PCSTR, DWORD, PSTR *);
static HRESULT (WINAPI *s_TranslateW)(PCWSTR, DWORD, PWSTR *);

static void Test_Translate(PCSTR Url, DWORD Flags, PCSTR Expected)
{
    HRESULT Wanted = Expected ? S_OK : URL_E_INVALID_SYNTAX, Result;
    PSTR ResultA = (PSTR)(ULONG_PTR)0x1234;
    PWSTR ResultW = NULL;
    WCHAR UrlW[256], ExpectedW[1024];

    StartSeh()
        Result = s_TranslateA(Url, Flags, &ResultA);
        ok(Result == Wanted, "A '%s', %lx: returned 0x%08lx\n", Url, Flags, Result);
        if (Expected && Result == S_OK)
        {
            ok(!strcmp(ResultA, Expected), "A '%s', %lx: '%s', expected '%s'\n", Url, Flags, ResultA, Expected);
            ok(LocalFree(ResultA) == NULL, "A '%s', %lx: LocalFree failed\n", Url, Flags);
        }
        else if (FAILED(Result))
        {
            ok(ResultA == NULL, "A '%s', %lx: pointer %p\n", Url, Flags, ResultA);
        }
    EndSeh(STATUS_SUCCESS)

    MultiByteToWideChar(CP_ACP, 0, Url, -1, UrlW, _countof(UrlW));
    StartSeh()
        Result = s_TranslateW(UrlW, Flags, &ResultW);
        ok(Result == Wanted, "W '%s', %lx: returned 0x%08lx\n", Url, Flags, Result);
        if (Expected && Result == S_OK)
        {
            MultiByteToWideChar(CP_ACP, 0, Expected, -1, ExpectedW, _countof(ExpectedW));
            ok(!wcscmp(ResultW, ExpectedW), "W '%s', %lx: '%ls', expected '%ls'\n", Url, Flags, ResultW, ExpectedW);
            ok(LocalFree(ResultW) == NULL, "W '%s', %lx: LocalFree failed\n", Url, Flags);
        }
        else if (FAILED(Result))
        {
            ok(ResultW == NULL, "W '%s', %lx: pointer %p\n", Url, Flags, ResultW);
        }
    EndSeh(STATUS_SUCCESS)
}

static void Test_Unchanged(void)
{
    static const PCSTR Urls[] =
    {
        "http://host/a b", "HTTP://HOST/", "http:a", "http:", "http://", "http://host/../a", "https://host",
        "file:///C:/folder/file", "file:C:\\folder", "mailto:user@example.test", "about:blank", "x-urltest:a",
        "ab:", "a-b:c", "a+b:c", "a.b:80", "localhost:80",
    };
    DWORD Flags;
    UINT i;

    for (i = 0; i < _countof(Urls); i++)
    {
        for (Flags = 0; Flags <= (GUESS | DEFAULT); Flags++)
            Test_Translate(Urls[i], Flags, Urls[i]);
    }
}

static void Test_Paths(void)
{
    static const PCSTR Paths[][2] =
    {
        { "C:\\folder\\a b", "file:///C:/folder/a%20b" },
        { "C:\\a%b#c?d", "file:///C:/a%25b%23c%3Fd" },
        { "C:\\a?b c\\d%41?e", "file:///C:/a%3Fb%20c/d%2541%3Fe" },
        { "C:\\a\\..\\b", "file:///C:/b" },
        { "C:/a/../b", "file:///C:/a/../b" },
        { "c:/folder", "file:///c:/folder" },
        { "C:\\", "file:///C:/" },
        { "C:", "file:///C:/" },
        { "C:folder", "file:///C:folder" },
        { "\\\\server\\a share\\file#", "file://server/a%20share/file%23" },
        { "\\\\server\\a\\..\\b", "file://server/b" },
    };
    static const PCSTR Relative[][2] =
    {
        { "\\", "" },
        { "\\folder", "folder" },
        { "\\a\\..\\b", "b" },
        { "[::1]", "%5B::1%5D" },
        { "::1", "::1" },
        { "1:x", "1:x" },
        { "C|/x", "C%7C/x" },
    };
    WCHAR Saved[MAX_PATH], Root[MAX_PATH];
    CHAR Expected[64];
    DWORD Flags;
    UINT i;

    for (i = 0; i < _countof(Paths); i++)
    {
        for (Flags = 0; Flags <= (GUESS | DEFAULT); Flags++)
            Test_Translate(Paths[i][0], Flags, Paths[i][1]);
    }

    if (!GetCurrentDirectoryW(_countof(Saved), Saved) || !GetSystemWindowsDirectoryW(Root, _countof(Root)))
    {
        ok(FALSE, "No directory, error %lu\n", GetLastError());
        return;
    }
    Root[3] = UNICODE_NULL;
    if (!SetCurrentDirectoryW(Root))
    {
        ok(FALSE, "SetCurrentDirectory failed, error %lu\n", GetLastError());
        return;
    }
    for (i = 0; i < _countof(Relative); i++)
    {
        StringCchPrintfA(Expected, _countof(Expected), "file:///%c:/%s", (CHAR)Root[0], Relative[i][1]);
        for (Flags = 0; Flags <= (GUESS | DEFAULT); Flags++)
            Test_Translate(Relative[i][0], Flags, Expected);
    }
    ok(SetCurrentDirectoryW(Saved), "SetCurrentDirectory failed, error %lu\n", GetLastError());
}

static void Test_Schemes(void)
{
    static const PCSTR Guessed[][2] =
    {
        { "www.example.test", "http://www.example.test" },
        { "WWW.EXAMPLE", "http://WWW.EXAMPLE" },
        { "www.", "http://www." },
        { "www/a", "http://www/a" },
        { "www.example.test/a b", "http://www.example.test/a b" },
        { "ftp.example.test", "ftp://ftp.example.test" },
        { "home.example", "http://home.example" },
        { "mosaic.example", "http://mosaic.example" },
    };
    static const PCSTR Others[][2] =
    {
        { "", "http://" },
        { "www", "http://www" },
        { "ftp", "http://ftp" },
        { "http", "http://http" },
        { "example.test", "http://example.test" },
        { "user@example.test", "http://user@example.test" },
        { "127.0.0.1/x", "http://127.0.0.1/x" },
        { "/x", "http:///x" },
        { "#a", "http://#a" },
        { "a/b", "http://a/b" },
        { "a\\b", "http://a\\b" },
        { "a\tb", "http://a\tb" },
        { "a?b=c&d", "http://a?b=c&d" },
        { "a_b:c", "http://a_b:c" },
    };
    UINT i;

    for (i = 0; i < _countof(Guessed); i++)
    {
        Test_Translate(Guessed[i][0], 0, "");
        Test_Translate(Guessed[i][0], DEFAULT, "");
        Test_Translate(Guessed[i][0], GUESS, Guessed[i][1]);
        Test_Translate(Guessed[i][0], GUESS | DEFAULT, Guessed[i][1]);
        Test_Translate(Guessed[i][0], GUESS | 4, Guessed[i][1]);
    }
    for (i = 0; i < _countof(Others); i++)
    {
        Test_Translate(Others[i][0], 0, "");
        Test_Translate(Others[i][0], DEFAULT, "");
        Test_Translate(Others[i][0], GUESS, NULL);
        Test_Translate(Others[i][0], GUESS | DEFAULT, Others[i][1]);
    }
}

static BOOL GetSearchUrl(PSTR Url, DWORD Size)
{
    WCHAR Scope[64], Key[_countof(SEARCH_KEY) + _countof(Scope)];
    CHAR KeyA[_countof(Key)];
    DWORD Length = sizeof(Scope);

    if (RegGetValueW(HKEY_LOCAL_MACHINE, SEARCH_KEY, L"DefaultScope", RRF_RT_REG_SZ, NULL, Scope, &Length) != ERROR_SUCCESS)
        return FALSE;
    StringCchPrintfA(KeyA, _countof(KeyA), "%ls\\%ls", SEARCH_KEY, Scope);
    return RegGetValueA(HKEY_LOCAL_MACHINE, KeyA, "URL", RRF_RT_REG_SZ, NULL, Url, &Size) == ERROR_SUCCESS &&
           strstr(Url, SEARCH_TERMS) != NULL;
}

static void Test_LongSearch(PCSTR Prefix, PCSTR Suffix)
{
    static CHAR Url[3003], Expected[10000];
    PCSTR Escaped = Prefix ? "%25" : "%";
    PSTR Result = NULL;
    SIZE_T Length;
    HRESULT hr;
    UINT i;

    StringCchCopyA(Url, _countof(Url), "a ");
    memset(Url + 2, '%', _countof(Url) - 3);
    StringCchPrintfA(Expected, _countof(Expected), "%s", Prefix ? Prefix : "http://");
    StringCchCatA(Expected, _countof(Expected), Prefix ? "a+" : "a ");
    Length = strlen(Expected);
    for (i = 0; i < _countof(Url) - 3; i++)
    {
        memcpy(Expected + Length, Escaped, strlen(Escaped));
        Length += strlen(Escaped);
    }
    StringCchCopyA(Expected + Length, _countof(Expected) - Length, Prefix ? Suffix : "");

    StartSeh()
        hr = s_TranslateA(Url, GUESS | DEFAULT, &Result);
        ok(hr == S_OK, "Long search: returned 0x%08lx\n", hr);
        ok(Result && !strcmp(Result, Expected), "Long search: %u characters, expected %u\n",
           Result ? (UINT)strlen(Result) : 0, (UINT)strlen(Expected));
        LocalFree(Result);
    EndSeh(STATUS_SUCCESS)
}

static void Test_Search(void)
{
    static const PCSTR Tests[][2] =
    {
        { "a b", "a+b" },
        { "a  b", "a++b" },
        { "one two/three", "one+two%2Fthree" },
        { "? a b", "a+b" },
        { "?a", "a" },
        { "find a&b=c+d%", "find+a%26b%3Dc%2Bd%25" },
        { "\"a b\"", "%22a+b%22" },
        { "  www.example.test  ", "www.example.test" },
        { " http://host", "http%3A%2F%2Fhost" },
        { ".", "." },
        { ".\\x", ".%5Cx" },
    };
    CHAR Template[512], Expected[1024];
    PSTR Terms;
    HKEY Key;
    UINT i;

    if (RegOpenKeyExW(HKEY_CURRENT_USER, SEARCH_KEY, 0, KEY_READ, &Key) == ERROR_SUCCESS)
    {
        RegCloseKey(Key);
        skip("This user has search providers\n");
        return;
    }
    Terms = GetSearchUrl(Template, sizeof(Template)) ? strstr(Template, SEARCH_TERMS) : NULL;
    if (Terms)
        *Terms = ANSI_NULL;

    for (i = 0; i < _countof(Tests); i++)
    {
        if (Terms)
            StringCchPrintfA(Expected, _countof(Expected), "%s%s%s", Template, Tests[i][1], Terms + sizeof(SEARCH_TERMS) - 1);
        else
            StringCchPrintfA(Expected, _countof(Expected), "http://%s", Tests[i][0]);
        Test_Translate(Tests[i][0], 0, "");
        Test_Translate(Tests[i][0], DEFAULT, "");
        Test_Translate(Tests[i][0], GUESS, NULL);
        if (Terms || Tests[i][0][0] != ' ')
            Test_Translate(Tests[i][0], GUESS | DEFAULT, Expected);
    }

    if (is_reactos())
        Test_LongSearch(Terms ? Template : NULL, Terms ? Terms + sizeof(SEARCH_TERMS) - 1 : NULL);
}

START_TEST(TranslateURL)
{
    HMODULE Module;
    PSTR Result = NULL;
    HRESULT hr, Init;

    Module = LoadLibraryW(L"url.dll");
    ok(Module != NULL, "url.dll did not load, error %lu\n", GetLastError());
    if (!Module)
        return;
    s_TranslateA = (PVOID)GetProcAddress(Module, "TranslateURLA");
    s_TranslateW = (PVOID)GetProcAddress(Module, "TranslateURLW");
    ok(s_TranslateA && s_TranslateW, "TranslateURL is missing\n");
    if (!s_TranslateA || !s_TranslateW)
    {
        FreeLibrary(Module);
        return;
    }

    Test_Search();

    Init = CoInitialize(NULL);
    ok(Init == S_OK, "CoInitialize returned 0x%08lx\n", Init);

    StartSeh()
        Result = NULL;
        hr = s_TranslateA(NULL, GUESS | DEFAULT, &Result);
        ok(hr == S_OK && Result && !strcmp(Result, "http://"), "NULL: 0x%08lx '%s'\n", hr, Result);
        LocalFree(Result);
    EndSeh(STATUS_SUCCESS)

    Test_Unchanged();
    Test_Paths();
    Test_Schemes();
    Test_Search();

    if (SUCCEEDED(Init))
        CoUninitialize();

    Init = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    ok(Init == S_OK, "CoInitializeEx returned 0x%08lx\n", Init);
    Test_Search();
    if (SUCCEEDED(Init))
        CoUninitialize();
    FreeLibrary(Module);
}
