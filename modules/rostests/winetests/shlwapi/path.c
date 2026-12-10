/* Unit test suite for Path functions
 *
 * Copyright 2002 Matthew Mastracci
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2.1 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin St, Fifth Floor, Boston, MA 02110-1301, USA
 */

#include <stdarg.h>
#include <stdio.h>

#include "wine/test.h"
#include "windef.h"
#include "winbase.h"
#include "winreg.h"
#include "shlwapi.h"
#include "wininet.h"

static void test_PathBuildRootBounds(void)
{
    static const struct
    {
        int drive;
        char expected[4];
    } cases[] =
    {
        {-1, {0, 'Y', 'Z', 0}},
        { 0, {'A', ':', '\\', 0}},
        {25, {'Z', ':', '\\', 0}},
        {26, {0, 'Y', 'Z', 0}},
    };
    unsigned int i, j;

    for (i = 0; i < ARRAY_SIZE(cases); ++i)
    {
        char ansi[4] = {'X', 'Y', 'Z', 0};
        WCHAR wide[4] = {'X', 'Y', 'Z', 0}, expected_w[4];
        char *result_a;
        WCHAR *result_w;
        DWORD error_a, error_w;

        for (j = 0; j < ARRAY_SIZE(expected_w); ++j)
            expected_w[j] = cases[i].expected[j];
        SetLastError(0x12345678);
        result_a = PathBuildRootA(ansi, cases[i].drive);
        error_a = GetLastError();
        SetLastError(0x12345678);
        result_w = PathBuildRootW(wide, cases[i].drive);
        error_w = GetLastError();

        ok(result_a == ansi, "Drive %d: unexpected ANSI result pointer %p.\n", cases[i].drive, result_a);
        ok(!memcmp(ansi, cases[i].expected, sizeof(ansi)), "Drive %d: unexpected ANSI root bytes %02x %02x %02x %02x.\n",
           cases[i].drive, (BYTE)ansi[0], (BYTE)ansi[1], (BYTE)ansi[2], (BYTE)ansi[3]);
        ok(error_a == 0x12345678, "Drive %d: unexpected ANSI last error %#lx.\n", cases[i].drive, error_a);
        ok(result_w == wide, "Drive %d: unexpected Unicode result pointer %p.\n", cases[i].drive, result_w);
        ok(!memcmp(wide, expected_w, sizeof(wide)), "Drive %d: unexpected Unicode root units %04x %04x %04x %04x.\n",
           cases[i].drive, wide[0], wide[1], wide[2], wide[3]);
        ok(error_w == 0x12345678, "Drive %d: unexpected Unicode last error %#lx.\n", cases[i].drive, error_w);
    }
}

static BOOL (WINAPI *pPathIsValidCharA)(char,DWORD);
#ifdef __REACTOS__
static void test_PathIsSystemFolderA(void)
{
    static const struct
    {
        DWORD attributes;
        BOOL expected;
    } cases[] =
    {
        {FILE_ATTRIBUTE_DIRECTORY, FALSE},
        {FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_SYSTEM, TRUE},
        {FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_READONLY, TRUE},
        {FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_HIDDEN, FALSE},
    };
    size_t i;

    for (i = 0; i < ARRAY_SIZE(cases); ++i)
    {
        BOOL result = PathIsSystemFolderA(NULL, cases[i].attributes);
        ok(!!result == cases[i].expected, "Attributes %#lx: got %d, expected %d\n",
           cases[i].attributes, result, cases[i].expected);
    }
}
#endif

static BOOL (WINAPI *pPathIsValidCharW)(WCHAR,DWORD);
#ifdef __REACTOS__
static void test_PathRemoveArgsW(void)
{
    static const struct
    {
        const WCHAR *input;
        const WCHAR *output;
    } cases[] =
    {
        {L"C:\\Tools\\viewer.exe --page 2", L"C:\\Tools\\viewer.exe"},
        {L"\"C:\\Program Files\\Viewer\\viewer.exe\" --page 2", L"\"C:\\Program Files\\Viewer\\viewer.exe\""},
        {L"C:\\Tools\\viewer.exe", L"C:\\Tools\\viewer.exe"},
        {L"\"C:\\Tools\\r\u00e9sum\u00e9.exe\" --preview", L"\"C:\\Tools\\r\xe9sum\xe9.exe\""},
    };
    size_t i;

    for (i = 0; i < ARRAY_SIZE(cases); ++i)
    {
        WCHAR path[MAX_PATH];

        lstrcpyW(path, cases[i].input);
        PathRemoveArgsW(path);
        ok(!wcscmp(path, cases[i].output), "%s: got %s, expected %s\n",
           wine_dbgstr_w(cases[i].input), wine_dbgstr_w(path), wine_dbgstr_w(cases[i].output));
    }
}
#endif

static LPWSTR  (WINAPI *pPathCombineW)(LPWSTR, LPCWSTR, LPCWSTR);
#ifdef __REACTOS__
static void test_PathRemoveArgsA(void)
{
    static const struct
    {
        const char *input;
        const char *expected;
    } cases[] =
    {
        {"C:\\Tools\\viewer.exe --page 2", "C:\\Tools\\viewer.exe"},
        {"\"C:\\Program Files\\Viewer\\viewer.exe\" --page 2", "\"C:\\Program Files\\Viewer\\viewer.exe\""},
        {"C:\\Tools\\viewer.exe", "C:\\Tools\\viewer.exe"},
        {"\"C:\\Tools\\report.exe\" --preview", "\"C:\\Tools\\report.exe\""},
    };
    size_t i;

    for (i = 0; i < ARRAY_SIZE(cases); ++i)
    {
        char path[MAX_PATH];

        lstrcpyA(path, cases[i].input);
        PathRemoveArgsA(path);
        ok(!strcmp(path, cases[i].expected), "Input %s: got %s, expected %s\n",
           wine_dbgstr_a(cases[i].input), wine_dbgstr_a(path), wine_dbgstr_a(cases[i].expected));
    }
}
#endif

static HRESULT (WINAPI *pPathCreateFromUrlA)(LPCSTR, LPSTR, LPDWORD, DWORD);
#ifdef __REACTOS__
static void test_PathIsContentTypeW(void)
{
    static const WCHAR html[] = L"text/html";
    static const struct
    {
        const WCHAR *name;
        const WCHAR *extension;
        BOOL expected;
    } cases[] =
    {
        {L"notes.htm", L".htm", TRUE},
        {L"notes.HTML", L".HTML", TRUE},
        {L"notes.txt", L".txt", FALSE},
        {L"notes", NULL, FALSE},
    };
    size_t i;

    for (i = 0; i < ARRAY_SIZE(cases); ++i)
    {
        BOOL result;

        if (cases[i].extension)
        {
            WCHAR content_type[64];
            DWORD size = sizeof(content_type);
            LONG status = RegGetValueW(HKEY_CLASSES_ROOT, cases[i].extension, L"Content Type",
                                       RRF_RT_REG_SZ, NULL, content_type, &size);
            BOOL registered_html = status == ERROR_SUCCESS && !lstrcmpiW(content_type, html);

            if (registered_html != cases[i].expected)
            {
                skip("Unexpected content type registration for %s\n", wine_dbgstr_w(cases[i].extension));
                continue;
            }
        }

        result = PathIsContentTypeW(cases[i].name, html);
        ok(!!result == cases[i].expected, "%s: got %d, expected %d\n",
           wine_dbgstr_w(cases[i].name), result, cases[i].expected);
    }
}
#endif

static HRESULT (WINAPI *pPathCreateFromUrlW)(LPCWSTR, LPWSTR, LPDWORD, DWORD);
#ifdef __REACTOS__
static void test_PathIsDirectoryW(void)
{
    static const BOOL expected[] = { FILE_ATTRIBUTE_DIRECTORY, FILE_ATTRIBUTE_DIRECTORY, FALSE, FALSE };
    static const WCHAR file[] = L"\\ntdll.dll";
    static const WCHAR missing[] = L"\\libernt-folder-probe-missing-1416";
    WCHAR paths[ARRAY_SIZE(expected)][MAX_PATH];
    UINT length;
    size_t i;

    length = GetWindowsDirectoryW(paths[0], MAX_PATH);
    if (!length || length >= MAX_PATH)
    {
        skip("Cannot obtain the Windows directory\n");
        return;
    }
    length = GetSystemDirectoryW(paths[1], MAX_PATH);
    if (!length || length + ARRAY_SIZE(missing) > MAX_PATH || length + ARRAY_SIZE(file) > MAX_PATH)
    {
        skip("Cannot obtain a sufficiently short system directory\n");
        return;
    }
    lstrcpyW(paths[2], paths[1]);
    lstrcpyW(paths[3], paths[1]);
    lstrcatW(paths[2], file);
    lstrcatW(paths[3], missing);

    for (i = 0; i < ARRAY_SIZE(expected); ++i)
    {
        DWORD attributes = GetFileAttributesW(paths[i]);
        BOOL result;

        if ((i < 3 && (attributes == INVALID_FILE_ATTRIBUTES ||
                       !!(attributes & FILE_ATTRIBUTE_DIRECTORY) != (i < 2))) ||
            (i == 3 && attributes != INVALID_FILE_ATTRIBUTES))
        {
            skip("Unexpected fixture attributes for %s\n", wine_dbgstr_w(paths[i]));
            continue;
        }
        result = PathIsDirectoryW(paths[i]);
        ok(result == expected[i], "%s: got %d, expected %d\n",
           wine_dbgstr_w(paths[i]), result, expected[i]);
    }
}
#endif

static HRESULT (WINAPI *pPathCreateFromUrlAlloc)(LPCWSTR, LPWSTR*, DWORD);
#ifdef __REACTOS__
static void test_PathMakePrettyW(void)
{
    static const struct
    {
        const WCHAR *input;
        const WCHAR *output;
        BOOL expected;
    } cases[] =
    {
        {L"C:\\DOCS\\WEEKLY.TXT", L"C:\\docs\\weekly.txt", TRUE},
        {L"C:\\Docs\\Mixed.txt", L"C:\\Docs\\Mixed.txt", FALSE},
        {L"README", L"Readme", TRUE},
        {L"D:\\ARCHIVES\\R\u00c9SUM\u00c9.TXT", L"D:\\archives\\r\u00e9sum\u00e9.txt", TRUE},
    };
    size_t i;

    for (i = 0; i < ARRAY_SIZE(cases); ++i)
    {
        WCHAR path[MAX_PATH];
        BOOL result;

        lstrcpyW(path, cases[i].input);
        result = PathMakePrettyW(path);
        ok(!!result == cases[i].expected, "%s: got %d, expected %d\n",
           wine_dbgstr_w(cases[i].input), result, cases[i].expected);
        ok(!lstrcmpW(path, cases[i].output), "%s: got %s, expected %s\n",
           wine_dbgstr_w(cases[i].input), wine_dbgstr_w(path), wine_dbgstr_w(cases[i].output));
    }
}
#endif

static BOOL    (WINAPI *pPathAppendA)(LPSTR, LPCSTR);
#ifdef __REACTOS__
static void test_PathIsDirectoryA(void)
{
    static const BOOL expected[] = { FILE_ATTRIBUTE_DIRECTORY, FILE_ATTRIBUTE_DIRECTORY, FALSE, FALSE };
    static const char file[] = "\\ntdll.dll";
    static const char missing[] = "\\libernt-ansi-folder-probe-missing";
    char paths[ARRAY_SIZE(expected)][MAX_PATH];
    UINT length;
    size_t i;

    length = GetWindowsDirectoryA(paths[0], MAX_PATH);
    if (!length || length >= MAX_PATH)
    {
        skip("Cannot obtain the Windows directory\n");
        return;
    }
    length = GetSystemDirectoryA(paths[1], MAX_PATH);
    if (!length || length + ARRAY_SIZE(missing) > MAX_PATH || length + ARRAY_SIZE(file) > MAX_PATH)
    {
        skip("Cannot obtain a sufficiently short system directory\n");
        return;
    }
    lstrcpyA(paths[2], paths[1]);
    lstrcpyA(paths[3], paths[1]);
    lstrcatA(paths[2], file);
    lstrcatA(paths[3], missing);

    for (i = 0; i < ARRAY_SIZE(expected); ++i)
    {
        DWORD attributes = GetFileAttributesA(paths[i]);
        BOOL result;

        if ((i < 3 && (attributes == INVALID_FILE_ATTRIBUTES ||
                       !!(attributes & FILE_ATTRIBUTE_DIRECTORY) != (i < 2))) ||
            (i == 3 && attributes != INVALID_FILE_ATTRIBUTES))
        {
            skip("Unexpected fixture attributes for %s\n", wine_dbgstr_a(paths[i]));
            continue;
        }
        result = PathIsDirectoryA(paths[i]);
        ok(result == expected[i], "%s: got %d, expected %d\n",
           wine_dbgstr_a(paths[i]), result, expected[i]);
    }
}
#endif

static BOOL    (WINAPI *pPathUnExpandEnvStringsA)(LPCSTR, LPSTR, UINT);
#ifdef __REACTOS__
static void test_PathIsContentTypeA(void)
{
    static const struct
    {
        const char *path;
        BOOL expected;
    } cases[] =
    {
        {"notes.htm", TRUE},
        {"notes.HTM", TRUE},
        {"notes.txt", FALSE},
        {"notes", FALSE},
    };
    size_t i;

    for (i = 0; i < ARRAY_SIZE(cases); ++i)
    {
        BOOL result = PathIsContentTypeA(cases[i].path, "text/html");

        ok(!!result == cases[i].expected, "Path %s: got %d, expected %d\n",
           wine_dbgstr_a(cases[i].path), result, cases[i].expected);
    }
}
#endif

static BOOL    (WINAPI *pPathUnExpandEnvStringsW)(LPCWSTR, LPWSTR, UINT);
#ifdef __REACTOS__
static void test_PathIsNetworkPath(void)
{
    static const struct
    {
        const char *ansi;
        const WCHAR *wide;
        BOOL expected;
    } cases[] =
    {
        {"\\\\server\\documents\\report.txt", L"\\\\server\\documents\\report.txt", TRUE},
        {"\\\\server\\documents\\resume.txt", L"\\\\server\\documents\\r\u00e9sum\u00e9.txt", TRUE},
        {"notes\\report.txt", L"notes\\report.txt", FALSE},
        {"\\Docs\\report.txt", L"\\Docs\\report.txt", FALSE},
    };
    size_t i;

    for (i = 0; i < ARRAY_SIZE(cases); ++i)
    {
        BOOL result = PathIsNetworkPathA(cases[i].ansi);
        ok(!!result == cases[i].expected, "PathIsNetworkPathA(%s): got %d, expected %d\n",
           cases[i].ansi, result, cases[i].expected);

        result = PathIsNetworkPathW(cases[i].wide);
        ok(!!result == cases[i].expected, "PathIsNetworkPathW(%s): got %d, expected %d\n",
           wine_dbgstr_w(cases[i].wide), result, cases[i].expected);
    }
}
#endif

static BOOL    (WINAPI *pPathIsRelativeA)(LPCSTR);
#ifdef __REACTOS__
static void test_PathIsSystemFolderW(void)
{
    static const struct
    {
        DWORD attributes;
        BOOL expected;
    } cases[] =
    {
        {FILE_ATTRIBUTE_DIRECTORY, FALSE},
        {FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_SYSTEM, TRUE},
        {FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_READONLY, TRUE},
        {FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_HIDDEN, FALSE},
    };
    size_t i;

    for (i = 0; i < ARRAY_SIZE(cases); ++i)
    {
        BOOL result = PathIsSystemFolderW(NULL, cases[i].attributes);
        ok(!!result == cases[i].expected, "Attributes %#lx: got %d, expected %d\n",
           cases[i].attributes, result, cases[i].expected);
    }
}
#endif

static BOOL    (WINAPI *pPathIsRelativeW)(LPCWSTR);

static void test_PathCanonicalizeW(void)
{
    static const struct
    {
        LPCWSTR input, expected;
    } cases[] =
    {
        {L"C:\\Docs\\.\\report.txt", L"C:\\Docs\\report.txt"},
        {L"D:\\Projects\\.\\Notes", L"D:\\Projects\\Notes"},
        {L"C:\\Donn\u00e9es\\.\\photo.png", L"C:\\Donn\u00e9es\\photo.png"},
        {L"archive\\.\\index.txt", L"archive\\index.txt"},
    };
    unsigned int i;

    for (i = 0; i < ARRAY_SIZE(cases); ++i)
    {
        WCHAR path[MAX_PATH] = {0};
        BOOL result = PathCanonicalizeW(path, cases[i].input);

        ok(result, "Case %u, expected success.\n", i);
        ok(result && !lstrcmpW(path, cases[i].expected), "Case %u, got %s, expected %s.\n",
           i, wine_dbgstr_w(path), wine_dbgstr_w(cases[i].expected));
    }
}

/* ################ */

static void test_PathFindExtensionW(void)
{
    static const struct
    {
        LPCWSTR path;
        unsigned int offset;
        WCHAR first;
    } cases[] =
    {
        {L"C:\\Donn\u00e9es\\notes.txt", 16, L'.'},
        {L"C:\\Docs.v2\\notes", 16, 0},
        {L"photo.raw.png", 9, L'.'},
        {L"README", 6, 0},
    };
    unsigned int i;

    for (i = 0; i < ARRAY_SIZE(cases); i++)
    {
        LPCWSTR extension = PathFindExtensionW(cases[i].path);
        LPCWSTR expected = cases[i].path + cases[i].offset;

        ok(extension == expected, "Case %u, got extension pointer %p, expected %p.\n",
           i, extension, expected);
        ok(extension == expected && *extension == cases[i].first,
           "Case %u, expected %04x at the extension pointer.\n", i, cases[i].first);
    }
}

static const struct {
    const char *url;
    const char *path;
    DWORD ret, todo;
} TEST_PATHFROMURL[] = {
    /* 0 leading slash */
    {"file:c:/foo/bar", "c:\\foo\\bar", S_OK, 0},
    {"file:c|/foo/bar", "c:\\foo\\bar", S_OK, 0},
    {"file:cx|/foo/bar", "cx|\\foo\\bar", S_OK, 0},
    {"file:c:foo/bar", "c:foo\\bar", S_OK, 0},
    {"file:c|foo/bar", "c:foo\\bar", S_OK, 0},
    {"file:c:/foo%20ba%2fr", "c:\\foo ba/r", S_OK, 0},
    {"file:foo%20ba%2fr", "foo ba/r", S_OK, 0},
    {"file:foo/bar/", "foo\\bar\\", S_OK, 0},

    /* 1 leading (back)slash */
    {"file:/c:/foo/bar", "c:\\foo\\bar", S_OK, 0},
    {"file:\\c:/foo/bar", "c:\\foo\\bar", S_OK, 0},
    {"file:/c|/foo/bar", "c:\\foo\\bar", S_OK, 0},
    {"file:/cx|/foo/bar", "\\cx|\\foo\\bar", S_OK, 0},
    {"file:/c:foo/bar", "c:foo\\bar", S_OK, 0},
    {"file:/c|foo/bar", "c:foo\\bar", S_OK, 0},
    {"file:/c:/foo%20ba%2fr", "c:\\foo ba/r", S_OK, 0},
    {"file:/foo%20ba%2fr", "\\foo ba/r", S_OK, 0},
    {"file:/foo/bar/", "\\foo\\bar\\", S_OK, 0},

    /* 2 leading (back)slashes */
    {"file://c:/foo/bar", "c:\\foo\\bar", S_OK, 0},
    {"file://c:/d:/foo/bar", "c:\\d:\\foo\\bar", S_OK, 0},
    {"file://c|/d|/foo/bar", "c:\\d|\\foo\\bar", S_OK, 0},
    {"file://cx|/foo/bar", "\\\\cx|\\foo\\bar", S_OK, 0},
    {"file://c:foo/bar", "c:foo\\bar", S_OK, 0},
    {"file://c|foo/bar", "c:foo\\bar", S_OK, 0},
    {"file://c:/foo%20ba%2fr", "c:\\foo%20ba%2fr", S_OK, 0},
    {"file://c%3a/foo/../bar", "\\\\c:\\foo\\..\\bar", S_OK, 0},
    {"file://c%7c/foo/../bar", "\\\\c|\\foo\\..\\bar", S_OK, 0},
    {"file://foo%20ba%2fr", "\\\\foo ba/r", S_OK, 0},
    {"file://localhost/c:/foo/bar", "c:\\foo\\bar", S_OK, 0},
    {"file://localhost/c:/foo%20ba%5Cr", "c:\\foo ba\\r", S_OK, 0},
    {"file://LocalHost/c:/foo/bar", "c:\\foo\\bar", S_OK, 0},
    {"file:\\\\localhost\\c:\\foo\\bar", "c:\\foo\\bar", S_OK, 0},
    {"file://incomplete", "\\\\incomplete", S_OK, 0},

    /* 3 leading (back)slashes (omitting hostname) */
    {"file:///c:/foo/bar", "c:\\foo\\bar", S_OK, 0},
    {"File:///c:/foo/bar", "c:\\foo\\bar", S_OK, 0},
    {"file:///c:/foo%20ba%2fr", "c:\\foo ba/r", S_OK, 0},
    {"file:///foo%20ba%2fr", "\\foo ba/r", S_OK, 0},
    {"file:///foo/bar/", "\\foo\\bar\\", S_OK, 0},
    {"file:///localhost/c:/foo/bar", "\\localhost\\c:\\foo\\bar", S_OK, 0},

    /* 4 leading (back)slashes */
    {"file:////c:/foo/bar", "c:\\foo\\bar", S_OK, 0},
    {"file:////c:/foo%20ba%2fr", "c:\\foo%20ba%2fr", S_OK, 0},
    {"file:////foo%20ba%2fr", "\\\\foo%20ba%2fr", S_OK, 0},

    /* 5 and more leading (back)slashes */
    {"file://///c:/foo/bar", "\\\\c:\\foo\\bar", S_OK, 0},
    {"file://///c:/foo%20ba%2fr", "\\\\c:\\foo ba/r", S_OK, 0},
    {"file://///foo%20ba%2fr", "\\\\foo ba/r", S_OK, 0},
    {"file://////c:/foo/bar", "\\\\c:\\foo\\bar", S_OK, 0},

    /* Leading (back)slashes cannot be escaped */
    {"file:%2f%2flocalhost%2fc:/foo/bar", "//localhost/c:\\foo\\bar", S_OK, 0},
    {"file:%5C%5Clocalhost%5Cc:/foo/bar", "\\\\localhost\\c:\\foo\\bar", S_OK, 0},

    /* Hostname handling */
    {"file://l%6fcalhost/c:/foo/bar", "\\\\localhostc:\\foo\\bar", S_OK, 0},
    {"file://localhost:80/c:/foo/bar", "\\\\localhost:80c:\\foo\\bar", S_OK, 0},
    {"file://host/c:/foo/bar", "\\\\hostc:\\foo\\bar", S_OK, 0},
    {"file://host//c:/foo/bar", "\\\\host\\\\c:\\foo\\bar", S_OK, 0},
    {"file://host/\\c:/foo/bar", "\\\\host\\\\c:\\foo\\bar", S_OK, 0},
    {"file://host/c:foo/bar", "\\\\hostc:foo\\bar", S_OK, 0},
    {"file://host/foo/bar", "\\\\host\\foo\\bar", S_OK, 0},
    {"file:\\\\host\\c:\\foo\\bar", "\\\\hostc:\\foo\\bar", S_OK, 0},
    {"file:\\\\host\\ca\\foo\\bar", "\\\\host\\ca\\foo\\bar", S_OK, 0},
    {"file:\\\\host\\c|\\foo\\bar", "\\\\hostc|\\foo\\bar", S_OK, 0},
    {"file:\\%5Chost\\c:\\foo\\bar", "\\\\host\\c:\\foo\\bar", S_OK, 0},
    {"file:\\\\host\\cx:\\foo\\bar", "\\\\host\\cx:\\foo\\bar", S_OK, 0},
    {"file:///host/c:/foo/bar", "\\host\\c:\\foo\\bar", S_OK, 0},

    /* Not file URLs */
    {"c:\\foo\\bar", NULL, E_INVALIDARG, 0},
    {"foo/bar", NULL, E_INVALIDARG, 0},
    {"http://foo/bar", NULL, E_INVALIDARG, 0},

    /* query and NUL escape */
    {"file:///c:/a.txt?x", "c:\\a.txt", S_OK, 0},
    {"file:///c:/a.txt?x=%41", "c:\\a.txt", S_OK, 0},
    {"file:///c:/a.txt?%00", "c:\\a.txt", S_OK, 0},
    {"file:///c:/a.txt#f", "c:\\a.txt#f", S_OK, 0},
    {"file://host/a?b", "\\\\host\\a", S_OK, 0},
    {"file:///a?b?c", "\\a", S_OK, 0},
    {"file:///c:/a%00b.txt", NULL, E_INVALIDARG, 0},
};


#ifdef __REACTOS__
static void test_PathIsURLW(void)
{
    static const struct
    {
        const WCHAR *input;
        BOOL expected;
    } cases[] =
    {
        {L"https://example.test/docs", TRUE},
        {L"file:///C:/Notes/report.txt", TRUE},
        {L"C:\\Notes\\report.txt", FALSE},
        {L"report.txt", FALSE},
    };
    size_t i;

    for (i = 0; i < ARRAY_SIZE(cases); ++i)
    {
        BOOL result = PathIsURLW(cases[i].input);
        ok(!!result == cases[i].expected, "%s: got %d, expected %d\n",
           wine_dbgstr_w(cases[i].input), result, cases[i].expected);
    }
}
#endif

static struct {
    const char *path;
    BOOL expect;
} TEST_PATH_IS_URL[] = {
    {"http://foo/bar", TRUE},
    {"c:\\foo\\bar", FALSE},
    {"c:/foo/bar", FALSE},
    {"foo://foo/bar", TRUE},
    {"foo\\bar", FALSE},
    {"foo.bar", FALSE},
    {"bogusscheme:", TRUE},
    {"http:partial", TRUE},
    {"www.winehq.org", FALSE},
    /* More examples that the user might enter as the browser start page */
    {"winehq.org", FALSE},
    {"ftp.winehq.org", FALSE},
    {"http://winehq.org", TRUE},
    {"http://www.winehq.org", TRUE},
    {"https://winehq.org", TRUE},
    {"https://www.winehq.org", TRUE},
    {"ftp://winehq.org", TRUE},
    {"ftp://ftp.winehq.org", TRUE},
    {"file://does_not_exist.txt", TRUE},
    {"about:blank", TRUE},
    {"about:home", TRUE},
    {"about:mozilla", TRUE},
    /* scheme is case independent */
    {"HTTP://www.winehq.org", TRUE},
    /* a space at the start is not allowed */
    {" http://www.winehq.org", FALSE},
    {"", FALSE},
    {NULL, FALSE}
};

static void test_PathAddBackslashW(void)
{
    static const struct
    {
        LPCWSTR path, expected;
        unsigned int offset;
    } cases[] =
    {
        {L"C:\\Docs", L"C:\\Docs\\", 8},
        {L"C:\\Docs\\", L"C:\\Docs\\", 8},
        {L"C:\\Donn\u00e9es", L"C:\\Donn\u00e9es\\", 11},
        {L"C:\\", L"C:\\", 3},
    };
    unsigned int i;

    for (i = 0; i < ARRAY_SIZE(cases); ++i)
    {
        WCHAR path[MAX_PATH];
        WCHAR *end;

        lstrcpyW(path, cases[i].path);
        end = PathAddBackslashW(path);
        ok(end == path + cases[i].offset, "Case %u, got %p, expected %p.\n",
           i, end, path + cases[i].offset);
        ok(!lstrcmpW(path, cases[i].expected), "Case %u, got %s, expected %s.\n",
           i, wine_dbgstr_w(path), wine_dbgstr_w(cases[i].expected));
    }
}

static const struct {
    const char *path;
    const char *result;
} TEST_PATH_UNQUOTE_SPACES[] = {
    { "abcdef",                    "abcdef"         },
    { "\"abcdef\"",                "abcdef"         },
    { "\"abcdef",                  "\"abcdef"       },
    { "abcdef\"",                  "abcdef\""       },
    { "\"\"abcdef\"\"",            "\"abcdef\""     },
    { "abc\"def",                  "abc\"def"       },
    { "\"abc\"def",                "\"abc\"def"     },
    { "\"abc\"def\"",              "abc\"def"       },
    { "\'abcdef\'",                "\'abcdef\'"     },
    { "\"\"",                      ""               },
    { "\"",                        ""               }
};

#ifdef __REACTOS__
static void test_PathMatchSpecW(void)
{
    static const struct
    {
        const WCHAR *name;
        const WCHAR *pattern;
        BOOL expected;
    } cases[] =
    {
        {L"report.txt", L"*.txt", TRUE},
        {L"report.TXT", L"*.txt", TRUE},
        {L"r\u00e9sum\u00e9.txt", L"r?sum?.txt", TRUE},
        {L"report.bin", L"*.txt", FALSE},
    };
    size_t i;

    for (i = 0; i < ARRAY_SIZE(cases); ++i)
    {
        BOOL result = PathMatchSpecW(cases[i].name, cases[i].pattern);
        ok(!!result == cases[i].expected, "%s against %s: got %d, expected %d\n",
           wine_dbgstr_w(cases[i].name), wine_dbgstr_w(cases[i].pattern), result, cases[i].expected);
    }
}
#endif

/* ################ */

static void test_PathStripPathW(void)
{
    static const struct
    {
        LPCWSTR input, expected;
        int length;
    } cases[] =
    {
        {L"C:\\Docs\\report.txt", L"report.txt", 10},
        {L"C:\\Docs\\r\u00e9sum\u00e9.txt", L"r\u00e9sum\u00e9.txt", 10},
        {L"C:\\Pictures\\archive.raw.png", L"archive.raw.png", 15},
        {L"D:\\Files\\README", L"README", 6},
    };
    unsigned int i;

    for (i = 0; i < ARRAY_SIZE(cases); ++i)
    {
        WCHAR path[MAX_PATH];
        int length;

        lstrcpyW(path, cases[i].input);
        PathStripPathW(path);
        length = lstrlenW(path);
        ok(length == cases[i].length, "Case %u, got length %d, expected %d.\n",
           i, length, cases[i].length);
        ok(!lstrcmpW(path, cases[i].expected), "Case %u, got %s, expected %s.\n",
           i, wine_dbgstr_w(path), wine_dbgstr_w(cases[i].expected));
    }
}

static LPWSTR GetWideString(const char *src)
{
  WCHAR *ret;

  if (!src)
    return NULL;

  ret = malloc(2 * INTERNET_MAX_URL_LENGTH * sizeof(WCHAR));

  MultiByteToWideChar(CP_ACP, 0, src, -1, ret, INTERNET_MAX_URL_LENGTH);

  return ret;
}

/* ################ */

static void test_PathStripToRoot(void)
{
    static const struct
    {
        const char *ansi;
        const WCHAR *wide;
        const char *expected;
        const WCHAR *expected_w;
        BOOL success;
    } cases[] =
    {
        {"C:\\d", L"C:\\d", "C:\\", L"C:\\", TRUE},
        {"D:\\", L"D:\\", "D:\\", L"D:\\", TRUE},
        {"\\\\s\\shr\\f", L"\\\\s\\shr\\f", "\\\\s\\shr", L"\\\\s\\shr", TRUE},
        {"folder", L"folder", "", L"", FALSE},
    };
    unsigned int i;

    for (i = 0; i < ARRAY_SIZE(cases); i++)
    {
        CHAR ansi[MAX_PATH];
        WCHAR wide[MAX_PATH];
        BOOL result_a, result_w;

        lstrcpyA(ansi, cases[i].ansi);
        lstrcpyW(wide, cases[i].wide);
        result_a = PathStripToRootA(ansi);
        result_w = PathStripToRootW(wide);
        ok(!!result_a == cases[i].success && !lstrcmpA(ansi, cases[i].expected),
           "Unexpected PathStripToRootA result for %s.\n", cases[i].ansi);
        ok(!!result_w == cases[i].success && !lstrcmpW(wide, cases[i].expected_w),
           "Unexpected PathStripToRootW result for %s.\n", cases[i].ansi);
    }
}

static void test_PathSearchAndQualify(void)
{
    WCHAR path1[] = {'c',':','\\','f','o','o',0};
    WCHAR expect1[] = {'c',':','\\','f','o','o',0};
    WCHAR path2[] = {'c',':','f','o','o',0};
    WCHAR c_drive[] = {'c',':',0}; 
    WCHAR foo[] = {'f','o','o',0}; 
    WCHAR path3[] = {'\\','f','o','o',0};
    WCHAR winini[] = {'w','i','n','.','i','n','i',0};
    WCHAR out[MAX_PATH];
    WCHAR cur_dir[MAX_PATH];
    WCHAR dot[] = {'.',0};

    /* c:\foo */
    ok(PathSearchAndQualifyW(path1, out, MAX_PATH) != 0,
       "PathSearchAndQualify rets 0\n");
    ok(!lstrcmpiW(out, expect1), "strings don't match\n");

    /* c:foo */
    ok(PathSearchAndQualifyW(path2, out, MAX_PATH) != 0,
       "PathSearchAndQualify rets 0\n");
    GetFullPathNameW(c_drive, MAX_PATH, cur_dir, NULL);
    PathAddBackslashW(cur_dir);
    lstrcatW(cur_dir, foo);
    ok(!lstrcmpiW(out, cur_dir), "strings don't match\n");    

    /* foo */
    ok(PathSearchAndQualifyW(foo, out, MAX_PATH) != 0,
       "PathSearchAndQualify rets 0\n");
    GetFullPathNameW(dot, MAX_PATH, cur_dir, NULL);
    PathAddBackslashW(cur_dir);
    lstrcatW(cur_dir, foo);
    ok(!lstrcmpiW(out, cur_dir), "strings don't match\n");    

    /* \foo */
    ok(PathSearchAndQualifyW(path3, out, MAX_PATH) != 0,
       "PathSearchAndQualify rets 0\n");
    GetFullPathNameW(dot, MAX_PATH, cur_dir, NULL);
    lstrcpyW(cur_dir + 2, path3);
    ok(!lstrcmpiW(out, cur_dir), "strings don't match\n");

    /* win.ini */
    ok(PathSearchAndQualifyW(winini, out, MAX_PATH) != 0,
       "PathSearchAndQualify rets 0\n");
    if(!SearchPathW(NULL, winini, NULL, MAX_PATH, cur_dir, NULL))
        GetFullPathNameW(winini, MAX_PATH, cur_dir, NULL);
    ok(!lstrcmpiW(out, cur_dir), "strings don't match\n");

}

static void test_PathCompactPathEx(void)
{
    static const struct
    {
        const char *ansi;
        const WCHAR *wide;
        UINT display_limit;
        BOOL success_a, success_w;
        const char *expected_a;
        const WCHAR *expected_w;
    } cases[] =
    {
        {"a.txt", L"a.txt", 32, TRUE, TRUE, "a.txt", L"a.txt"},
        {"C:\\folder\\notes.txt", L"C:\\folder\\notes.txt", 16, TRUE, TRUE, "C:...\\notes.txt", L"C:...\\notes.txt"},
        {"report-long-name.txt", L"report-long-name.txt", 12, TRUE, TRUE, "report-l...", L"report-l..."},
        {"C:\\a\\path.txt", L"C:\\a\\path.txt", 20, TRUE, TRUE, "C:\\a\\path.txt", L"C:\\a\\path.txt"},
    };
    unsigned int i;

    for (i = 0; i < ARRAY_SIZE(cases); i++)
    {
        CHAR ansi[MAX_PATH] = {0};
        WCHAR wide[MAX_PATH] = {0};
        BOOL result_a, result_w;

        result_a = PathCompactPathExA(ansi, cases[i].ansi, cases[i].display_limit, 0);
        result_w = PathCompactPathExW(wide, cases[i].wide, cases[i].display_limit, 0);
        ok(!!result_a == cases[i].success_a && (!result_a || !lstrcmpA(ansi, cases[i].expected_a)),
           "Unexpected PathCompactPathExA result for %s.\n", cases[i].ansi);
        ok(!!result_w == cases[i].success_w && (!result_w || !lstrcmpW(wide, cases[i].expected_w)),
           "Unexpected PathCompactPathExW result for %s.\n", cases[i].ansi);
    }
}

static void test_PathCreateFromUrl(void)
{
    size_t i;
    char ret_path[INTERNET_MAX_URL_LENGTH];
    DWORD len, len2, ret;
    WCHAR ret_pathW[INTERNET_MAX_URL_LENGTH];
    WCHAR *pathW, *urlW;

    if (!pPathCreateFromUrlA) {
        win_skip("PathCreateFromUrlA not found\n");
        return;
    }

    /* Won't say how much is needed without a buffer */
    len = 0xdeca;
    ret = pPathCreateFromUrlA("file://foo", NULL, &len, 0);
    ok(ret == E_INVALIDARG, "got 0x%08lx expected E_INVALIDARG\n", ret);
    ok(len == 0xdeca, "got %lx expected 0xdeca\n", len);

    /* Test the decoding itself */
    for (i = 0; i < ARRAY_SIZE(TEST_PATHFROMURL); i++) {
        len = INTERNET_MAX_URL_LENGTH;
        ret = pPathCreateFromUrlA(TEST_PATHFROMURL[i].url, ret_path, &len, 0);
        todo_wine_if (TEST_PATHFROMURL[i].todo & 0x1)
            ok(ret == TEST_PATHFROMURL[i].ret, "ret %08lx from url %s\n", ret, TEST_PATHFROMURL[i].url);
        if(SUCCEEDED(ret) && TEST_PATHFROMURL[i].path) {
            if(!(TEST_PATHFROMURL[i].todo & 0x2)) {
                ok(!lstrcmpiA(ret_path, TEST_PATHFROMURL[i].path), "got %s expected %s from url %s\n", ret_path, TEST_PATHFROMURL[i].path,  TEST_PATHFROMURL[i].url);
                ok(len == strlen(ret_path), "ret len %ld from url %s\n", len, TEST_PATHFROMURL[i].url);
            } else todo_wine
                /* Wrong string, don't bother checking the length */
                ok(!lstrcmpiA(ret_path, TEST_PATHFROMURL[i].path), "got %s expected %s from url %s\n", ret_path, TEST_PATHFROMURL[i].path,  TEST_PATHFROMURL[i].url);
        }

        if (pPathCreateFromUrlW) {
            len = INTERNET_MAX_URL_LENGTH;
            pathW = GetWideString(TEST_PATHFROMURL[i].path);
            urlW = GetWideString(TEST_PATHFROMURL[i].url);
            ret = pPathCreateFromUrlW(urlW, ret_pathW, &len, 0);
            WideCharToMultiByte(CP_ACP, 0, ret_pathW, -1, ret_path, sizeof(ret_path),NULL,NULL);
            todo_wine_if (TEST_PATHFROMURL[i].todo & 0x1)
                ok(ret == TEST_PATHFROMURL[i].ret, "ret %08lx from url L\"%s\"\n", ret, TEST_PATHFROMURL[i].url);
            if(SUCCEEDED(ret) && TEST_PATHFROMURL[i].path) {
                if(!(TEST_PATHFROMURL[i].todo & 0x2)) {
                    ok(!lstrcmpiW(ret_pathW, pathW), "got %s expected %s from url L\"%s\"\n",
                       ret_path, TEST_PATHFROMURL[i].path, TEST_PATHFROMURL[i].url);
                    ok(len == lstrlenW(ret_pathW), "ret len %ld from url L\"%s\"\n", len, TEST_PATHFROMURL[i].url);
                } else todo_wine
                    /* Wrong string, don't bother checking the length */
                    ok(!lstrcmpiW(ret_pathW, pathW), "got %s expected %s from url L\"%s\"\n",
                       ret_path, TEST_PATHFROMURL[i].path, TEST_PATHFROMURL[i].url);
            }

            if (SUCCEEDED(ret))
            {
                /* Check what happens if the buffer is too small */
                len2 = 2;
                ret = pPathCreateFromUrlW(urlW, ret_pathW, &len2, 0);
                ok(ret == E_POINTER, "ret %08lx, expected E_POINTER from url %s\n", ret, TEST_PATHFROMURL[i].url);
                todo_wine_if (TEST_PATHFROMURL[i].todo & 0x4)
                    ok(len2 == len + 1, "got len = %ld expected %ld from url %s\n", len2, len + 1, TEST_PATHFROMURL[i].url);
            }

            free(urlW);
            free(pathW);
        }
    }

    if (pPathCreateFromUrlAlloc)
    {
        static const WCHAR fileW[] = {'f','i','l','e',':','/','/','f','o','o',0};
        static const WCHAR fooW[] = {'\\','\\','f','o','o',0};

        pathW = NULL;
        ret = pPathCreateFromUrlAlloc(fileW, &pathW, 0);
        ok(ret == S_OK, "got 0x%08lx expected S_OK\n", ret);
        ok(lstrcmpiW(pathW, fooW) == 0, "got %s expected %s\n", wine_dbgstr_w(pathW), wine_dbgstr_w(fooW));
        LocalFree(pathW);
    }
}


static void test_PathIsFileSpec(void)
{
    static const struct
    {
        const char *ansi;
        const WCHAR *wide;
        BOOL expect;
    } cases[] =
    {
        {"report.txt", L"report.txt", TRUE},
        {"work\\report.txt", L"work\\report.txt", FALSE},
        {"C:\\report.txt", L"C:\\report.txt", FALSE},
        {"report", L"report", TRUE},
    };
    unsigned int i;

    for (i = 0; i < ARRAY_SIZE(cases); i++)
    {
        ok(PathIsFileSpecA(cases[i].ansi) == cases[i].expect,
           "Unexpected PathIsFileSpecA result for %s.\n", cases[i].ansi);
        ok(PathIsFileSpecW(cases[i].wide) == cases[i].expect,
           "Unexpected PathIsFileSpecW result for %s.\n", cases[i].ansi);
    }
}

static void test_PathIsUrl(void)
{
    size_t i;
    BOOL ret;

    for (i = 0; i < ARRAY_SIZE(TEST_PATH_IS_URL); i++) {
        ret = PathIsURLA(TEST_PATH_IS_URL[i].path);
        ok(ret == TEST_PATH_IS_URL[i].expect,
           "returned %d from path %s, expected %d\n", ret, TEST_PATH_IS_URL[i].path,
           TEST_PATH_IS_URL[i].expect);
    }
}

static void test_PathAppendW(void)
{
    static const struct
    {
        LPCWSTR path, more, expected;
        BOOL succeeds;
    } cases[] =
    {
        {L"C:\\Docs", L"notes.txt", L"C:\\Docs\\notes.txt", TRUE},
        {L"C:\\Docs\\", L"notes.txt", L"C:\\Docs\\notes.txt", TRUE},
        {L"C:\\Donn\u00e9es", L"photo.png", L"C:\\Donn\u00e9es\\photo.png", TRUE},
        {L"C:\\", L"Archive", L"C:\\Archive", TRUE},
    };
    unsigned int i;

    for (i = 0; i < ARRAY_SIZE(cases); ++i)
    {
        WCHAR path[MAX_PATH];
        BOOL result;

        lstrcpyW(path, cases[i].path);
        result = PathAppendW(path, cases[i].more);
        ok(!!result == cases[i].succeeds, "Case %u, got %d, expected %d.\n",
           i, result, cases[i].succeeds);
        ok(!lstrcmpW(path, cases[i].expected), "Case %u, got %s, expected %s.\n",
           i, wine_dbgstr_w(path), wine_dbgstr_w(cases[i].expected));
    }
}

static const DWORD SHELL_charclass[] =
{
    0x00000000, 0x00000000, 0x00000000, 0x00000000,
    0x00000000, 0x00000000, 0x00000000, 0x00000000,
    0x00000000, 0x00000000, 0x00000000, 0x00000000,
    0x00000000, 0x00000000, 0x00000000, 0x00000000,
    0x00000000, 0x00000000, 0x00000000, 0x00000000,
    0x00000000, 0x00000000, 0x00000000, 0x00000000,
    0x00000000, 0x00000000, 0x00000000, 0x00000000,
    0x00000000, 0x00000000, 0x00000000, 0x00000000,
    0x00000080, 0x00000100, 0x00000200, 0x00000100,
    0x00000100, 0x00000100, 0x00000100, 0x00000100,
    0x00000100, 0x00000100, 0x00000002, 0x00000100,
    0x00000040, 0x00000100, 0x00000004, 0x00000000,
    0x00000100, 0x00000100, 0x00000100, 0x00000100,
    0x00000100, 0x00000100, 0x00000100, 0x00000100,
    0x00000100, 0x00000100, 0x00000010, 0x00000020,
    0x00000000, 0x00000100, 0x00000000, 0x00000001,
    0x00000100, 0xffffffff, 0xffffffff, 0xffffffff,
    0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,
    0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,
    0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,
    0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,
    0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,
    0xffffffff, 0xffffffff, 0xffffffff, 0x00000100,
    0x00000008, 0x00000100, 0x00000100, 0x00000100,
    0x00000100, 0xffffffff, 0xffffffff, 0xffffffff,
    0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,
    0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,
    0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,
    0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,
    0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,
    0xffffffff, 0xffffffff, 0xffffffff, 0x00000100,
    0x00000000, 0x00000100, 0x00000100
};

static void test_PathFindSuffixArray(void)
{
    static const struct
    {
        LPCSTR ansi;
        LPCWSTR wide;
        LPCSTR expect_a;
        LPCWSTR expect_w;
    } cases[] =
    {
        {"note.txt", L"note.txt", ".txt", L".txt"},
        {"config.cfg", L"config.cfg", ".cfg", L".cfg"},
        {"note.TXT", L"note.TXT", NULL, NULL},
        {"photo.png", L"photo.png", NULL, NULL},
    };
    LPCSTR suffix_a[] = {".txt", ".log", ".cfg"};
    LPCWSTR suffix_w[] = {L".txt", L".log", L".cfg"};
    unsigned int i;

    for (i = 0; i < ARRAY_SIZE(cases); i++)
    {
        LPCSTR result_a = PathFindSuffixArrayA(cases[i].ansi, suffix_a, ARRAY_SIZE(suffix_a));
        LPCWSTR result_w = PathFindSuffixArrayW(cases[i].wide, suffix_w, ARRAY_SIZE(suffix_w));

        ok(result_a ? cases[i].expect_a && !lstrcmpA(result_a, cases[i].expect_a) : !cases[i].expect_a,
           "Unexpected PathFindSuffixArrayA result for %s.\n", cases[i].ansi);
        ok(result_w ? cases[i].expect_w && !lstrcmpW(result_w, cases[i].expect_w) : !cases[i].expect_w,
           "Unexpected PathFindSuffixArrayW result for %s.\n", cases[i].ansi);
    }
}

static void test_PathIsValidCharA(void)
{
    BOOL ret;
    unsigned int c;

    /* For whatever reason, PathIsValidCharA and PathAppendA share the same
     * ordinal number in some native versions. Check this to prevent a crash.
     */
    if (!pPathIsValidCharA || pPathIsValidCharA == (void*)pPathAppendA)
    {
        win_skip("PathIsValidCharA isn't available\n");
        return;
    }

    for (c = 0; c < 0x7f; c++)
    {
        ret = pPathIsValidCharA( c, ~0U );
        ok ( ret || !SHELL_charclass[c], "PathIsValidCharA failed: 0x%02x got 0x%08x\n", c, ret );
    }

    for (c = 0x7f; c <= 0xff; c++)
    {
        ret = pPathIsValidCharA( c, ~0U );
        ok ( ret, "PathIsValidCharA failed: 0x%02x got 0x%08x\n", c, ret );
    }
}

static void test_PathGetCharType(void)
{
    static const struct
    {
        UCHAR ch;
        UINT expect;
    } cases[] =
    {
        {'a', GCT_LFNCHAR | GCT_SHORTCHAR},
        {'.', GCT_LFNCHAR | GCT_SHORTCHAR},
        {'?', GCT_WILD},
        {'*', GCT_WILD},
    };
    unsigned int i;

    for (i = 0; i < ARRAY_SIZE(cases); i++)
    {
        UINT ret = PathGetCharTypeA(cases[i].ch);

        ok(ret == cases[i].expect, "PathGetCharTypeA('%c') returned %#x, expected %#x.\n",
           cases[i].ch, ret, cases[i].expect);
        ret = PathGetCharTypeW(cases[i].ch);
        ok(ret == cases[i].expect, "PathGetCharTypeW('%c') returned %#x, expected %#x.\n",
           cases[i].ch, ret, cases[i].expect);
    }
}

static void test_PathIsValidCharW(void)
{
    BOOL ret;
    unsigned int c;

    if (!pPathIsValidCharW)
    {
        win_skip("PathIsValidCharW isn't available\n");
        return;
    }

    for (c = 0; c < 0x7f; c++)
    {
        ret = pPathIsValidCharW( c, ~0U );
        ok ( ret || !SHELL_charclass[c], "PathIsValidCharW failed: 0x%02x got 0x%08x\n", c, ret );
    }

    for (c = 0x007f; c <= 0xffff; c++)
    {
        ret = pPathIsValidCharW( c, ~0U );
        ok ( ret, "PathIsValidCharW failed: 0x%02x got 0x%08x\n", c, ret );
    }
}

static void test_PathRemoveBackslash(void)
{
    static const struct
    {
        const char *ansi;
        const WCHAR *wide;
        const char *expected;
        const WCHAR *expected_w;
    } cases[] =
    {
        {"C:\\", L"C:\\", "C:\\", L"C:\\"},
        {"C:\\dir\\", L"C:\\dir\\", "C:\\dir", L"C:\\dir"},
        {"folder\\", L"folder\\", "folder", L"folder"},
        {"folder", L"folder", "folder", L"folder"},
    };
    unsigned int i;

    for (i = 0; i < ARRAY_SIZE(cases); i++)
    {
        CHAR ansi[MAX_PATH];
        WCHAR wide[MAX_PATH];

        lstrcpyA(ansi, cases[i].ansi);
        lstrcpyW(wide, cases[i].wide);
        PathRemoveBackslashA(ansi);
        PathRemoveBackslashW(wide);
        ok(!lstrcmpA(ansi, cases[i].expected),
           "Unexpected PathRemoveBackslashA result for %s.\n", cases[i].ansi);
        ok(!lstrcmpW(wide, cases[i].expected_w),
           "Unexpected PathRemoveBackslashW result for %s.\n", cases[i].ansi);
    }
}

static void test_PathMakePretty(void)
{
   char buff[MAX_PATH];

#ifdef __REACTOS__
    test_PathMakePrettyW();
#endif
   ok (PathMakePrettyA(NULL) == FALSE, "PathMakePretty: NULL path succeeded\n");
   buff[0] = '\0';
   ok (PathMakePrettyA(buff) == TRUE, "PathMakePretty: Empty path failed\n");

   strcpy(buff, "C:\\A LONG FILE NAME WITH \\SPACES.TXT");
   ok (PathMakePrettyA(buff) == TRUE, "PathMakePretty: Long UC name failed\n");
   ok (strcmp(buff, "C:\\a long file name with \\spaces.txt") == 0,
       "PathMakePretty: Long UC name not changed\n");

   strcpy(buff, "C:\\A LONG FILE NAME WITH \\MixedCase.TXT");
   ok (PathMakePrettyA(buff) == FALSE, "PathMakePretty: Long MC name succeeded\n");
   ok (strcmp(buff, "C:\\A LONG FILE NAME WITH \\MixedCase.TXT") == 0,
       "PathMakePretty: Failed but modified path\n");

   strcpy(buff, "TEST");
   ok (PathMakePrettyA(buff) == TRUE,  "PathMakePretty: Short name failed\n");
   ok (strcmp(buff, "Test") == 0,  "PathMakePretty: 1st char lowercased %s\n", buff);
}

static void test_PathFindFileName(void)
{
    static const struct
    {
        const char *ansi;
        const WCHAR *wide;
        unsigned int index;
    } cases[] =
    {
        {"note.txt", L"note.txt", 0},
        {"dir\\x.txt", L"dir\\x.txt", 4},
        {"C:\\x.txt", L"C:\\x.txt", 3},
        {"C:\\d\\x", L"C:\\d\\x", 5},
    };
    unsigned int i;

    for (i = 0; i < ARRAY_SIZE(cases); i++)
    {
        ok(PathFindFileNameA(cases[i].ansi) == cases[i].ansi + cases[i].index,
           "Unexpected PathFindFileNameA result for %s.\n", cases[i].ansi);
        ok(PathFindFileNameW(cases[i].wide) == cases[i].wide + cases[i].index,
           "Unexpected PathFindFileNameW result for %s.\n", cases[i].ansi);
    }
}

static void test_PathMatchSpec(void)
{
    static const char file[] = "c:\\foo\\bar\\filename.ext";
    static const char spec1[] = ".ext";
    static const char spec2[] = "*.ext";
    static const char spec3[] = "*.ext ";
    static const char spec4[] = "  *.ext";
    static const char spec5[] = "* .ext";
    static const char spec6[] = "*. ext";
    static const char spec7[] = "* . ext";
    static const char spec8[] = "*.e?t";
    static const char spec9[] = "filename.ext";
    static const char spec10[] = "*bar\\filename.ext";
    static const char spec11[] = " foo; *.ext";
    static const char spec12[] = "*.ext;*.bar";
    static const char spec13[] = "*bar*";

    ok (PathMatchSpecA(file, spec1) == FALSE, "PathMatchSpec: Spec1 failed\n");
    ok (PathMatchSpecA(file, spec2) == TRUE, "PathMatchSpec: Spec2 failed\n");
    ok (PathMatchSpecA(file, spec3) == FALSE, "PathMatchSpec: Spec3 failed\n");
    ok (PathMatchSpecA(file, spec4) == TRUE, "PathMatchSpec: Spec4 failed\n");
    todo_wine ok (PathMatchSpecA(file, spec5) == TRUE, "PathMatchSpec: Spec5 failed\n");
    todo_wine ok (PathMatchSpecA(file, spec6) == TRUE, "PathMatchSpec: Spec6 failed\n");
    ok (PathMatchSpecA(file, spec7) == FALSE, "PathMatchSpec: Spec7 failed\n");
    ok (PathMatchSpecA(file, spec8) == TRUE, "PathMatchSpec: Spec8 failed\n");
    ok (PathMatchSpecA(file, spec9) == FALSE, "PathMatchSpec: Spec9 failed\n");
    ok (PathMatchSpecA(file, spec10) == TRUE, "PathMatchSpec: Spec10 failed\n");
    ok (PathMatchSpecA(file, spec11) == TRUE, "PathMatchSpec: Spec11 failed\n");
    ok (PathMatchSpecA(file, spec12) == TRUE, "PathMatchSpec: Spec12 failed\n");
    ok (PathMatchSpecA(file, spec13) == TRUE, "PathMatchSpec: Spec13 failed\n");
}

static void test_PathRemoveExtension(void)
{
    static const struct
    {
        const char *ansi;
        const WCHAR *wide;
        const char *ansi_expected;
        const WCHAR *wide_expected;
    } cases[] =
    {
        {"a.txt", L"a.txt", "a", L"a"},
        {"a", L"a", "a", L"a"},
        {"d.x\\a", L"d.x\\a", "d.x\\a", L"d.x\\a"},
        {"a.b.c", L"a.b.c", "a.b", L"a.b"},
    };
    unsigned int i;

    for (i = 0; i < ARRAY_SIZE(cases); i++)
    {
        CHAR ansi[MAX_PATH];
        WCHAR wide[MAX_PATH];

        lstrcpyA(ansi, cases[i].ansi);
        lstrcpyW(wide, cases[i].wide);
        PathRemoveExtensionA(ansi);
        PathRemoveExtensionW(wide);
        ok(!lstrcmpA(ansi, cases[i].ansi_expected),
           "Unexpected PathRemoveExtensionA result for %s.\n", cases[i].ansi);
        ok(!lstrcmpW(wide, cases[i].wide_expected),
           "Unexpected PathRemoveExtensionW result for %s.\n", cases[i].ansi);
    }
}

static void test_PathCombineW(void)
{
    LPWSTR wszString, wszString2;
    WCHAR wbuf[MAX_PATH+1], wstr1[MAX_PATH] = {'C',':','\\',0}, wstr2[MAX_PATH];
    static const WCHAR expout[] = {'C',':','\\','A','A',0};
    int i;

    if (!pPathCombineW)
    {
        win_skip("PathCombineW isn't available\n");
        return;
    }

    wszString2 = malloc(MAX_PATH * sizeof(WCHAR));

    /* NULL test */
    wszString = pPathCombineW(NULL, NULL, NULL);
    ok (wszString == NULL, "Expected a NULL return\n");

    /* Some NULL */
    wszString2[0] = 'a';
    wszString = pPathCombineW(wszString2, NULL, NULL);
    ok (wszString == NULL ||
        broken(wszString[0] == 'a'), /* Win95 and some W2K */
        "Expected a NULL return\n");
    ok (wszString2[0] == 0 ||
        broken(wszString2[0] == 'a'), /* Win95 and some W2K */
        "Destination string not empty\n");

    free(wszString2);

    /* overflow test */
    wstr2[0] = wstr2[1] = wstr2[2] = 'A';
    for (i=3; i<MAX_PATH/2; i++)
        wstr1[i] = wstr2[i] = 'A';
    wstr1[(MAX_PATH/2) - 1] = wstr2[MAX_PATH/2] = 0;
    memset(wbuf, 0xbf, sizeof(wbuf));

    wszString = pPathCombineW(wbuf, wstr1, wstr2);
    ok(wszString == NULL, "Expected a NULL return\n");
    ok(wbuf[0] == 0 ||
       broken(wbuf[0] == 0xbfbf), /* Win95 and some W2K */
       "Buffer contains data\n");

    /* PathCombineW can be used in place */
    wstr1[3] = 0;
    wstr2[2] = 0;
    ok(PathCombineW(wstr1, wstr1, wstr2) == wstr1, "Expected a wstr1 return\n");
    ok(StrCmpW(wstr1, expout) == 0, "Unexpected PathCombine output\n");
}


#define LONG_LEN (MAX_PATH * 2)
#define HALF_LEN (MAX_PATH / 2 + 1)

static void test_PathAddExtension(void)
{
    static const struct
    {
        const char *ansi;
        const WCHAR *wide;
        const char *expected;
        const WCHAR *expected_w;
        BOOL added;
    } cases[] =
    {
        {"note", L"note", "note.txt", L"note.txt", TRUE},
        {"note.txt", L"note.txt", "note.txt", L"note.txt", FALSE},
        {"dir.x\\n", L"dir.x\\n", "dir.x\\n.txt", L"dir.x\\n.txt", TRUE},
        {"a.b.c", L"a.b.c", "a.b.c", L"a.b.c", FALSE},
    };
    unsigned int i;

    for (i = 0; i < ARRAY_SIZE(cases); i++)
    {
        CHAR ansi[MAX_PATH];
        WCHAR wide[MAX_PATH];
        BOOL added_a, added_w;

        lstrcpyA(ansi, cases[i].ansi);
        lstrcpyW(wide, cases[i].wide);
        added_a = PathAddExtensionA(ansi, ".txt");
        added_w = PathAddExtensionW(wide, L".txt");
        ok(!!added_a == cases[i].added && !lstrcmpA(ansi, cases[i].expected),
           "Unexpected PathAddExtensionA result for %s.\n", cases[i].ansi);
        ok(!!added_w == cases[i].added && !lstrcmpW(wide, cases[i].expected_w),
           "Unexpected PathAddExtensionW result for %s.\n", cases[i].ansi);
    }
}

static void test_PathCombineA(void)
{
    LPSTR str;
    char dest[MAX_PATH];
    char too_long[LONG_LEN];
    char one[HALF_LEN], two[HALF_LEN];

    /* try NULL dest */
    SetLastError(0xdeadbeef);
    str = PathCombineA(NULL, "C:\\", "one\\two\\three");
    ok(str == NULL, "Expected NULL, got %p\n", str);
    ok(GetLastError() == 0xdeadbeef, "Expected 0xdeadbeef, got %ld\n", GetLastError());

    /* try NULL dest and NULL directory */
    SetLastError(0xdeadbeef);
    str = PathCombineA(NULL, NULL, "one\\two\\three");
    ok(str == NULL, "Expected NULL, got %p\n", str);
    ok(GetLastError() == 0xdeadbeef, "Expected 0xdeadbeef, got %ld\n", GetLastError());

    /* try all NULL*/
    SetLastError(0xdeadbeef);
    str = PathCombineA(NULL, NULL, NULL);
    ok(str == NULL, "Expected NULL, got %p\n", str);
    ok(GetLastError() == 0xdeadbeef, "Expected 0xdeadbeef, got %ld\n", GetLastError());

    /* try NULL file part */
    SetLastError(0xdeadbeef);
    lstrcpyA(dest, "control");
    str = PathCombineA(dest, "C:\\", NULL);
    ok(str == dest, "Expected str == dest, got %p\n", str);
    ok(!lstrcmpA(str, "C:\\"), "Expected C:\\, got %s\n", str);
    ok(GetLastError() == 0xdeadbeef, "Expected 0xdeadbeef, got %ld\n", GetLastError());

    /* try empty file part */
    SetLastError(0xdeadbeef);
    lstrcpyA(dest, "control");
    str = PathCombineA(dest, "C:\\", "");
    ok(str == dest, "Expected str == dest, got %p\n", str);
    ok(!lstrcmpA(str, "C:\\"), "Expected C:\\, got %s\n", str);
    ok(GetLastError() == 0xdeadbeef, "Expected 0xdeadbeef, got %ld\n", GetLastError());

    /* try empty directory and file part */
    SetLastError(0xdeadbeef);
    lstrcpyA(dest, "control");
    str = PathCombineA(dest, "", "");
    ok(str == dest, "Expected str == dest, got %p\n", str);
    ok(!lstrcmpA(str, "\\") ||
       broken(!lstrcmpA(str, "control")), /* Win95 and some W2K */
       "Expected \\, got %s\n", str);
    ok(GetLastError() == 0xdeadbeef, "Expected 0xdeadbeef, got %ld\n", GetLastError());

    /* try NULL directory */
    SetLastError(0xdeadbeef);
    lstrcpyA(dest, "control");
    str = PathCombineA(dest, NULL, "one\\two\\three");
    ok(str == dest, "Expected str == dest, got %p\n", str);
    ok(!lstrcmpA(str, "one\\two\\three"), "Expected one\\two\\three, got %s\n", str);
    ok(GetLastError() == 0xdeadbeef, "Expected 0xdeadbeef, got %ld\n", GetLastError());

    /* try NULL directory and empty file part */
    SetLastError(0xdeadbeef);
    lstrcpyA(dest, "control");
    str = PathCombineA(dest, NULL, "");
    ok(str == dest, "Expected str == dest, got %p\n", str);
    ok(!lstrcmpA(str, "\\") ||
       broken(!lstrcmpA(str, "one\\two\\three")), /* Win95 and some W2K */
       "Expected \\, got %s\n", str);
    ok(GetLastError() == 0xdeadbeef ||
       broken(GetLastError() == ERROR_INVALID_PARAMETER), /* Win95 */
       "Expected 0xdeadbeef, got %ld\n", GetLastError());

    /* try NULL directory and file part */
    SetLastError(0xdeadbeef);
    lstrcpyA(dest, "control");
    str = PathCombineA(dest, NULL, NULL);
    ok(str == NULL ||
       broken(str != NULL), /* Win95 and some W2K */
       "Expected str == NULL, got %p\n", str);
    ok(!dest[0] || broken(!lstrcmpA(dest, "control")), /* Win95 and some W2K */
       "Expected 0 length, got %i\n", lstrlenA(dest));
    ok(GetLastError() == 0xdeadbeef, "Expected 0xdeadbeef, got %ld\n", GetLastError());

    /* try directory without backslash */
    SetLastError(0xdeadbeef);
    lstrcpyA(dest, "control");
    str = PathCombineA(dest, "C:", "one\\two\\three");
    ok(str == dest, "Expected str == dest, got %p\n", str);
    ok(!lstrcmpA(str, "C:\\one\\two\\three"), "Expected C:\\one\\two\\three, got %s\n", str);
    ok(GetLastError() == 0xdeadbeef, "Expected 0xdeadbeef, got %ld\n", GetLastError());

    /* try directory with backslash */
    SetLastError(0xdeadbeef);
    lstrcpyA(dest, "control");
    str = PathCombineA(dest, "C:\\", "one\\two\\three");
    ok(str == dest, "Expected str == dest, got %p\n", str);
    ok(!lstrcmpA(str, "C:\\one\\two\\three"), "Expected C:\\one\\two\\three, got %s\n", str);
    ok(GetLastError() == 0xdeadbeef, "Expected 0xdeadbeef, got %ld\n", GetLastError());

    /* try directory with backslash and file with prepended backslash */
    SetLastError(0xdeadbeef);
    lstrcpyA(dest, "control");
    str = PathCombineA(dest, "C:\\", "\\one\\two\\three");
    ok(str == dest, "Expected str == dest, got %p\n", str);
    ok(!lstrcmpA(str, "C:\\one\\two\\three"), "Expected C:\\one\\two\\three, got %s\n", str);
    ok(GetLastError() == 0xdeadbeef, "Expected 0xdeadbeef, got %ld\n", GetLastError());

    /* try previous test, with backslash appended as well */
    SetLastError(0xdeadbeef);
    lstrcpyA(dest, "control");
    str = PathCombineA(dest, "C:\\", "\\one\\two\\three\\");
    ok(str == dest, "Expected str == dest, got %p\n", str);
    ok(!lstrcmpA(str, "C:\\one\\two\\three\\"), "Expected C:\\one\\two\\three\\, got %s\n", str);
    ok(GetLastError() == 0xdeadbeef, "Expected 0xdeadbeef, got %ld\n", GetLastError());

    /* try a relative directory */
    SetLastError(0xdeadbeef);
    lstrcpyA(dest, "control");
    str = PathCombineA(dest, "relative\\dir", "\\one\\two\\three\\");
    ok(GetLastError() == 0xdeadbeef, "Expected 0xdeadbeef, got %ld\n", GetLastError());
    /* Vista fails which probably makes sense as PathCombineA expects an absolute dir */
    if (str)
    {
        ok(str == dest, "Expected str == dest, got %p\n", str);
        ok(!lstrcmpA(str, "one\\two\\three\\"), "Expected one\\two\\three\\, got %s\n", str);
    }

    /* try forward slashes */
    SetLastError(0xdeadbeef);
    lstrcpyA(dest, "control");
    str = PathCombineA(dest, "C:\\", "one/two/three\\");
    ok(str == dest, "Expected str == dest, got %p\n", str);
    ok(!lstrcmpA(str, "C:\\one/two/three\\"), "Expected one/two/three\\, got %s\n", str);
    ok(GetLastError() == 0xdeadbeef, "Expected 0xdeadbeef, got %ld\n", GetLastError());

    /* try a really weird directory */
    SetLastError(0xdeadbeef);
    lstrcpyA(dest, "control");
    str = PathCombineA(dest, "C:\\/\\/", "\\one\\two\\three\\");
    ok(str == dest, "Expected str == dest, got %p\n", str);
    ok(!lstrcmpA(str, "C:\\one\\two\\three\\"), "Expected C:\\one\\two\\three\\, got %s\n", str);
    ok(GetLastError() == 0xdeadbeef, "Expected 0xdeadbeef, got %ld\n", GetLastError());

    /* try periods */
    SetLastError(0xdeadbeef);
    lstrcpyA(dest, "control");
    str = PathCombineA(dest, "C:\\", "one\\..\\two\\.\\three");
    ok(str == dest, "Expected str == dest, got %p\n", str);
    ok(!lstrcmpA(str, "C:\\two\\three"), "Expected C:\\two\\three, got %s\n", str);
    ok(GetLastError() == 0xdeadbeef, "Expected 0xdeadbeef, got %ld\n", GetLastError());

    /* try .. as file */
    /* try forward slashes */
    SetLastError(0xdeadbeef);
    lstrcpyA(dest, "control");
    str = PathCombineA(dest, "C:\\", "..");
    ok(str == dest, "Expected str == dest, got %p\n", str);
    ok(!lstrcmpA(str, "C:\\"), "Expected C:\\, got %s\n", str);
    ok(GetLastError() == 0xdeadbeef, "Expected 0xdeadbeef, got %ld\n", GetLastError());

    /* try relative paths */
    /* try forward slashes */
    SetLastError(0xdeadbeef);
    lstrcpyA(dest, "control");
    str = PathCombineA(dest, "../../../one/two/", "*");
    ok(str == dest, "Expected str == dest, got %p\n", str);
    ok(!lstrcmpA(str, "../../../one/two/\\*"), "Expected ../../../one/two/\\*, got %s\n", str);
    ok(GetLastError() == 0xdeadbeef, "Expected 0xdeadbeef, got %ld\n", GetLastError());

    memset(too_long, 'a', LONG_LEN);
    too_long[LONG_LEN - 1] = '\0';

    /* try a file longer than MAX_PATH */
    SetLastError(0xdeadbeef);
    lstrcpyA(dest, "control");
    str = PathCombineA(dest, "C:\\", too_long);
    ok(str == NULL, "Expected str == NULL, got %p\n", str);
    ok(!dest[0] || broken(!lstrcmpA(dest, "control")), /* Win95 and some W2K */
       "Expected 0 length, got %i\n", lstrlenA(dest));
    todo_wine ok(GetLastError() == 0xdeadbeef, "Expected 0xdeadbeef, got %ld\n", GetLastError());

    /* try a directory longer than MAX_PATH */
    SetLastError(0xdeadbeef);
    lstrcpyA(dest, "control");
    str = PathCombineA(dest, too_long, "one\\two\\three");
    ok(str == NULL, "Expected str == NULL, got %p\n", str);
    ok(!dest[0] || broken(!lstrcmpA(dest, "control")), /* Win95 and some W2K */
       "Expected 0 length, got %i\n", lstrlenA(dest));
    todo_wine ok(GetLastError() == 0xdeadbeef, "Expected 0xdeadbeef, got %ld\n", GetLastError());

    memset(one, 'b', HALF_LEN);
    memset(two, 'c', HALF_LEN);
    one[HALF_LEN - 1] = '\0';
    two[HALF_LEN - 1] = '\0';

    /* destination string is longer than MAX_PATH, but not the constituent parts */
    SetLastError(0xdeadbeef);
    lstrcpyA(dest, "control");
    str = PathCombineA(dest, one, two);
    ok(str == NULL, "Expected str == NULL, got %p\n", str);
    ok(!dest[0] || broken(!lstrcmpA(dest, "control")), /* Win95 and some W2K */
       "Expected 0 length, got %i\n", lstrlenA(dest));
    ok(GetLastError() == 0xdeadbeef, "Expected 0xdeadbeef, got %ld\n", GetLastError());
}

static void test_PathIsSameRoot(void)
{
    static const struct
    {
        const char *ansi[2];
        const WCHAR *wide[2];
        BOOL expect;
    } cases[] =
    {
        {{"C:\\one", "C:\\two"}, {L"C:\\one", L"C:\\two"}, TRUE},
        {{"C:\\one", "D:\\one"}, {L"C:\\one", L"D:\\one"}, FALSE},
        {{"\\\\srv\\share\\one", "\\\\srv\\share\\two"}, {L"\\\\srv\\share\\one", L"\\\\srv\\share\\two"}, TRUE},
        {{"\\\\srv\\share\\one", "\\\\srv\\other\\one"}, {L"\\\\srv\\share\\one", L"\\\\srv\\other\\one"}, FALSE},
        {{"C:\\one", "c:\\two"}, {L"C:\\one", L"c:\\two"}, TRUE},
        {{"\\\\srv\\share\\one", "\\\\SRV\\SHARE\\two"}, {L"\\\\srv\\share\\one", L"\\\\SRV\\SHARE\\two"}, TRUE},
    };
    unsigned int i;

    for (i = 0; i < ARRAY_SIZE(cases); i++)
    {
        ok(PathIsSameRootA(cases[i].ansi[0], cases[i].ansi[1]) == cases[i].expect,
           "Unexpected PathIsSameRootA result for %s and %s.\n", cases[i].ansi[0], cases[i].ansi[1]);
        ok(PathIsSameRootW(cases[i].wide[0], cases[i].wide[1]) == cases[i].expect,
           "Unexpected PathIsSameRootW result for %s and %s.\n", cases[i].ansi[0], cases[i].ansi[1]);
    }
}

static void test_PathAddBackslash(void)
{
    LPSTR str;
    char path[MAX_PATH];
    char too_long[LONG_LEN];

    /* try a NULL path */
    SetLastError(0xdeadbeef);
    str = PathAddBackslashA(NULL);
    ok(str == NULL, "Expected str == NULL, got %p\n", str);
    ok(GetLastError() == 0xdeadbeef, "Expected 0xdeadbeef, got %ld\n", GetLastError());

    /* try an empty path */
    path[0] = '\0';
    SetLastError(0xdeadbeef);
    str = PathAddBackslashA(path);
    ok(str == (path + lstrlenA(path)), "Expected str to point to end of path, got %p\n", str);
    ok(!path[0], "Expected empty string, got %i\n", lstrlenA(path));
    ok(GetLastError() == 0xdeadbeef, "Expected 0xdeadbeef, got %ld\n", GetLastError());

    /* try a relative path */
    lstrcpyA(path, "one\\two");
    SetLastError(0xdeadbeef);
    str = PathAddBackslashA(path);
    ok(str == (path + lstrlenA(path)), "Expected str to point to end of path, got %p\n", str);
    ok(!lstrcmpA(path, "one\\two\\"), "Expected one\\two\\, got %s\n", path);
    ok(GetLastError() == 0xdeadbeef, "Expected 0xdeadbeef, got %ld\n", GetLastError());

    /* try periods */
    lstrcpyA(path, "one\\..\\two");
    SetLastError(0xdeadbeef);
    str = PathAddBackslashA(path);
    ok(str == (path + lstrlenA(path)), "Expected str to point to end of path, got %p\n", str);
    ok(!lstrcmpA(path, "one\\..\\two\\"), "Expected one\\..\\two\\, got %s\n", path);
    ok(GetLastError() == 0xdeadbeef, "Expected 0xdeadbeef, got %ld\n", GetLastError());

    /* try just a space */
    lstrcpyA(path, " ");
    SetLastError(0xdeadbeef);
    str = PathAddBackslashA(path);
    ok(str == (path + lstrlenA(path)), "Expected str to point to end of path, got %p\n", str);
    ok(!lstrcmpA(path, " \\"), "Expected  \\, got %s\n", path);
    ok(GetLastError() == 0xdeadbeef, "Expected 0xdeadbeef, got %ld\n", GetLastError());

    /* path already has backslash */
    lstrcpyA(path, "C:\\one\\");
    SetLastError(0xdeadbeef);
    str = PathAddBackslashA(path);
    ok(str == (path + lstrlenA(path)), "Expected str to point to end of path, got %p\n", str);
    ok(!lstrcmpA(path, "C:\\one\\"), "Expected C:\\one\\, got %s\n", path);
    ok(GetLastError() == 0xdeadbeef, "Expected 0xdeadbeef, got %ld\n", GetLastError());

    memset(too_long, 'a', LONG_LEN);
    too_long[LONG_LEN - 1] = '\0';

    /* path is longer than MAX_PATH */
    SetLastError(0xdeadbeef);
    str = PathAddBackslashA(too_long);
    ok(str == NULL, "Expected str == NULL, got %p\n", str);
    ok(GetLastError() == 0xdeadbeef, "Expected 0xdeadbeef, got %ld\n", GetLastError());

    test_PathAddBackslashW();
}

static void test_PathRemoveFileSpec(void)
{
    static const struct
    {
        const char *ansi;
        const WCHAR *wide;
        const char *expected;
        const WCHAR *expected_w;
        BOOL success;
    } cases[] =
    {
        {"C:\\", L"C:\\", "C:\\", L"C:\\", FALSE},
        {"C:\\dir\\x", L"C:\\dir\\x", "C:\\dir", L"C:\\dir", TRUE},
        {"x.txt", L"x.txt", "", L"", TRUE},
        {"dir\\x", L"dir\\x", "dir", L"dir", TRUE},
    };
    unsigned int i;

    for (i = 0; i < ARRAY_SIZE(cases); i++)
    {
        CHAR ansi[MAX_PATH];
        WCHAR wide[MAX_PATH];
        BOOL result_a, result_w;

        lstrcpyA(ansi, cases[i].ansi);
        lstrcpyW(wide, cases[i].wide);
        result_a = PathRemoveFileSpecA(ansi);
        result_w = PathRemoveFileSpecW(wide);
        ok(!!result_a == cases[i].success && !lstrcmpA(ansi, cases[i].expected),
           "Unexpected PathRemoveFileSpecA result for %s.\n", cases[i].ansi);
        ok(!!result_w == cases[i].success && !lstrcmpW(wide, cases[i].expected_w),
           "Unexpected PathRemoveFileSpecW result for %s.\n", cases[i].ansi);
    }
}

static void test_PathAppendA(void)
{
    char path[MAX_PATH];
    char too_long[LONG_LEN];
    char half[HALF_LEN];
    BOOL res;

    lstrcpyA(path, "C:\\one");

    /* try NULL pszMore */
    SetLastError(0xdeadbeef);
    res = PathAppendA(path, NULL);
    ok(!res, "Expected failure\n");
    ok(GetLastError() == 0xdeadbeef, "Expected 0xdeadbeef, got %ld\n", GetLastError());
    ok(!lstrcmpA(path, "C:\\one"), "Expected C:\\one, got %s\n", path);

    /* try empty pszMore */
    SetLastError(0xdeadbeef);
    res = PathAppendA(path, "");
    ok(res, "Expected success\n");
    ok(GetLastError() == 0xdeadbeef, "Expected 0xdeadbeef, got %ld\n", GetLastError());
    ok(!lstrcmpA(path, "C:\\one"), "Expected C:\\one, got %s\n", path);

    /* try NULL pszPath */
    SetLastError(0xdeadbeef);
    res = PathAppendA(NULL, "two\\three");
    ok(!res, "Expected failure\n");
    ok(GetLastError() == 0xdeadbeef, "Expected 0xdeadbeef, got %ld\n", GetLastError());

    /* try empty pszPath */
    path[0] = '\0';
    SetLastError(0xdeadbeef);
    res = PathAppendA(path, "two\\three");
    ok(res, "Expected success\n");
    ok(GetLastError() == 0xdeadbeef, "Expected 0xdeadbeef, got %ld\n", GetLastError());
    ok(!lstrcmpA(path, "two\\three"), "Expected \\two\\three, got %s\n", path);

    /* try empty pszPath and empty pszMore */
    path[0] = '\0';
    SetLastError(0xdeadbeef);
    res = PathAppendA(path, "");
    ok(res, "Expected success\n");
    ok(GetLastError() == 0xdeadbeef, "Expected 0xdeadbeef, got %ld\n", GetLastError());
    ok(!lstrcmpA(path, "\\"), "Expected \\, got %s\n", path);

    /* try legit params */
    lstrcpyA(path, "C:\\one");
    SetLastError(0xdeadbeef);
    res = PathAppendA(path, "two\\three");
    ok(res, "Expected success\n");
    ok(GetLastError() == 0xdeadbeef, "Expected 0xdeadbeef, got %ld\n", GetLastError());
    ok(!lstrcmpA(path, "C:\\one\\two\\three"), "Expected C:\\one\\two\\three, got %s\n", path);

    /* try pszPath with backslash after it */
    lstrcpyA(path, "C:\\one\\");
    SetLastError(0xdeadbeef);
    res = PathAppendA(path, "two\\three");
    ok(res, "Expected success\n");
    ok(GetLastError() == 0xdeadbeef, "Expected 0xdeadbeef, got %ld\n", GetLastError());
    ok(!lstrcmpA(path, "C:\\one\\two\\three"), "Expected C:\\one\\two\\three, got %s\n", path);

    /* try pszMore with backslash before it */
    lstrcpyA(path, "C:\\one");
    SetLastError(0xdeadbeef);
    res = PathAppendA(path, "\\two\\three");
    ok(res, "Expected success\n");
    ok(GetLastError() == 0xdeadbeef, "Expected 0xdeadbeef, got %ld\n", GetLastError());
    ok(!lstrcmpA(path, "C:\\one\\two\\three"), "Expected C:\\one\\two\\three, got %s\n", path);

    /* try pszMore with backslash after it */
    lstrcpyA(path, "C:\\one");
    SetLastError(0xdeadbeef);
    res = PathAppendA(path, "two\\three\\");
    ok(res, "Expected success\n");
    ok(GetLastError() == 0xdeadbeef, "Expected 0xdeadbeef, got %ld\n", GetLastError());
    ok(!lstrcmpA(path, "C:\\one\\two\\three\\"), "Expected C:\\one\\two\\three\\, got %s\n", path);

    /* try spaces in pszPath */
    lstrcpyA(path, "C: \\ one ");
    SetLastError(0xdeadbeef);
    res = PathAppendA(path, "two\\three");
    ok(res, "Expected success\n");
    ok(GetLastError() == 0xdeadbeef, "Expected 0xdeadbeef, got %ld\n", GetLastError());
    ok(!lstrcmpA(path, "C: \\ one \\two\\three"), "Expected C: \\ one \\two\\three, got %s\n", path);

    /* try spaces in pszMore */
    lstrcpyA(path, "C:\\one");
    SetLastError(0xdeadbeef);
    res = PathAppendA(path, " two \\ three ");
    ok(res, "Expected success\n");
    ok(GetLastError() == 0xdeadbeef, "Expected 0xdeadbeef, got %ld\n", GetLastError());
    ok(!lstrcmpA(path, "C:\\one\\ two \\ three "), "Expected 'C:\\one\\ two \\ three ', got %s\n", path);

    /* pszPath is too long */
    memset(too_long, 'a', LONG_LEN);
    too_long[LONG_LEN - 1] = '\0';
    SetLastError(0xdeadbeef);
    res = PathAppendA(too_long, "two\\three");
    ok(!res, "Expected failure\n");
    todo_wine ok(GetLastError() == 0xdeadbeef, "Expected 0xdeadbeef, got %ld\n", GetLastError());
    ok(!too_long[0] || broken(lstrlenA(too_long) == (LONG_LEN - 1)), /* Win95 and some W2K */
       "Expected length of too_long to be zero, got %i\n", lstrlenA(too_long));

    /* pszMore is too long */
    lstrcpyA(path, "C:\\one");
    memset(too_long, 'a', LONG_LEN);
    too_long[LONG_LEN - 1] = '\0';
    SetLastError(0xdeadbeef);
    res = PathAppendA(path, too_long);
    ok(!res, "Expected failure\n");
    todo_wine ok(GetLastError() == 0xdeadbeef, "Expected 0xdeadbeef, got %ld\n", GetLastError());
    ok(!path[0] || broken(!lstrcmpA(path, "C:\\one")), /* Win95 and some W2K */
       "Expected length of path to be zero, got %i\n", lstrlenA(path));

    /* both params combined are too long */
    memset(path, 'a', HALF_LEN);
    path[HALF_LEN - 1] = '\0';
    memset(half, 'b', HALF_LEN);
    half[HALF_LEN - 1] = '\0';
    SetLastError(0xdeadbeef);
    res = PathAppendA(path, half);
    ok(!res, "Expected failure\n");
    ok(!path[0] || broken(lstrlenA(path) == (HALF_LEN - 1)), /* Win95 and some W2K */
       "Expected length of path to be zero, got %i\n", lstrlenA(path));
    ok(GetLastError() == 0xdeadbeef, "Expected 0xdeadbeef, got %ld\n", GetLastError());

    test_PathAppendW();
}

static void test_PathMatchSpecEx(void)
{
    enum { SINGLE_PATTERN = 0, MULTIPLE_PATTERNS = 1 };
    static const struct
    {
        LPCSTR file_a, pattern_a;
        LPCWSTR file_w, pattern_w;
        DWORD flags;
        HRESULT expected_a, expected_w;
    } cases[] =
    {
        {"notes.txt", "*.txt", L"notes.txt", L"*.txt", SINGLE_PATTERN, S_OK, S_OK},
        {"photo.png", "*.txt", L"photo.png", L"*.txt", SINGLE_PATTERN, S_FALSE, S_FALSE},
        {"notes.txt", "*.log;*.txt", L"notes.txt", L"*.log;*.txt", MULTIPLE_PATTERNS, S_OK, S_OK},
        {"NOTE.TXT", "note.txt", L"NOTE.TXT", L"note.txt", SINGLE_PATTERN, S_OK, S_OK},
    };
    unsigned int i;

    for (i = 0; i < ARRAY_SIZE(cases); i++)
    {
        ok(PathMatchSpecExA(cases[i].file_a, cases[i].pattern_a, cases[i].flags) == cases[i].expected_a,
           "Unexpected PathMatchSpecExA result for %s and %s.\n", cases[i].file_a, cases[i].pattern_a);
        ok(PathMatchSpecExW(cases[i].file_w, cases[i].pattern_w, cases[i].flags) == cases[i].expected_w,
           "Unexpected PathMatchSpecExW result for %s and %s.\n", cases[i].file_a, cases[i].pattern_a);
    }
}

static void test_PathCanonicalizeA(void)
{
    char dest[LONG_LEN + MAX_PATH];
    char too_long[LONG_LEN];
    BOOL res;

    /* try a NULL source */
    lstrcpyA(dest, "test");
    SetLastError(0xdeadbeef);
    res = PathCanonicalizeA(dest, NULL);
    ok(!res, "Expected failure\n");
    ok(GetLastError() == ERROR_INVALID_PARAMETER, 
       "Expected ERROR_INVALID_PARAMETER, got %ld\n", GetLastError());
    ok(dest[0] == 0 || !lstrcmpA(dest, "test"),
       "Expected either an empty string (Vista) or test, got %s\n", dest);

    /* try an empty source */
    lstrcpyA(dest, "test");
    SetLastError(0xdeadbeef);
    res = PathCanonicalizeA(dest, "");
    ok(res, "Expected success\n");
    ok(GetLastError() == 0xdeadbeef, "Expected 0xdeadbeef, got %ld\n", GetLastError());
    ok(!lstrcmpA(dest, "\\") ||
       broken(!lstrcmpA(dest, "test")), /* Win95 and some W2K */
       "Expected \\, got %s\n", dest);

    /* try a NULL dest */
    SetLastError(0xdeadbeef);
    res = PathCanonicalizeA(NULL, "C:\\");
    ok(!res, "Expected failure\n");
    ok(GetLastError() == ERROR_INVALID_PARAMETER, 
       "Expected ERROR_INVALID_PARAMETER, got %ld\n", GetLastError());

    /* try empty dest */
    dest[0] = '\0';
    SetLastError(0xdeadbeef);
    res = PathCanonicalizeA(dest, "C:\\");
    ok(res, "Expected success\n");
    ok(GetLastError() == 0xdeadbeef, "Expected 0xdeadbeef, got %ld\n", GetLastError());
    ok(!lstrcmpA(dest, "C:\\"), "Expected C:\\, got %s\n", dest);

    /* try non-empty dest */
    lstrcpyA(dest, "test");
    SetLastError(0xdeadbeef);
    res = PathCanonicalizeA(dest, "C:\\");
    ok(res, "Expected success\n");
    ok(GetLastError() == 0xdeadbeef, "Expected 0xdeadbeef, got %ld\n", GetLastError());
    ok(!lstrcmpA(dest, "C:\\"), "Expected C:\\, got %s\n", dest);

    /* try a space for source */
    lstrcpyA(dest, "test");
    SetLastError(0xdeadbeef);
    res = PathCanonicalizeA(dest, " ");
    ok(res, "Expected success\n");
    ok(GetLastError() == 0xdeadbeef, "Expected 0xdeadbeef, got %ld\n", GetLastError());
    ok(!lstrcmpA(dest, " "), "Expected ' ', got %s\n", dest);

    /* try a relative path */
    lstrcpyA(dest, "test");
    SetLastError(0xdeadbeef);
    res = PathCanonicalizeA(dest, "one\\two");
    ok(res, "Expected success\n");
    ok(GetLastError() == 0xdeadbeef, "Expected 0xdeadbeef, got %ld\n", GetLastError());
    ok(!lstrcmpA(dest, "one\\two"), "Expected one\\two, got %s\n", dest);

    /* try current dir and previous dir */
    lstrcpyA(dest, "test");
    SetLastError(0xdeadbeef);
    res = PathCanonicalizeA(dest, "C:\\one\\.\\..\\two\\three\\..");
    ok(res, "Expected success\n");
    ok(GetLastError() == 0xdeadbeef, "Expected 0xdeadbeef, got %ld\n", GetLastError());
    ok(!lstrcmpA(dest, "C:\\two"), "Expected C:\\two, got %s\n", dest);

    /* try simple forward slashes */
    lstrcpyA(dest, "test");
    SetLastError(0xdeadbeef);
    res = PathCanonicalizeA(dest, "C:\\one/two/three\\four/five\\six");
    ok(res, "Expected success\n");
    ok(GetLastError() == 0xdeadbeef, "Expected 0xdeadbeef, got %ld\n", GetLastError());
    ok(!lstrcmpA(dest, "C:\\one/two/three\\four/five\\six"),
       "Expected C:\\one/two/three\\four/five\\six, got %s\n", dest);

    /* try simple forward slashes with same dir */
    lstrcpyA(dest, "test");
    SetLastError(0xdeadbeef);
    res = PathCanonicalizeA(dest, "C:\\one/.\\two");
    ok(res, "Expected success\n");
    ok(GetLastError() == 0xdeadbeef, "Expected 0xdeadbeef, got %ld\n", GetLastError());
    ok(!lstrcmpA(dest, "C:\\one/.\\two"), "Expected C:\\one/.\\two, got %s\n", dest);

    /* try simple forward slashes with change dir */
    lstrcpyA(dest, "test");
    SetLastError(0xdeadbeef);
    res = PathCanonicalizeA(dest, "C:\\one/.\\two\\..");
    ok(res, "Expected success\n");
    ok(GetLastError() == 0xdeadbeef, "Expected 0xdeadbeef, got %ld\n", GetLastError());
    ok(!lstrcmpA(dest, "C:\\one/.") ||
       !lstrcmpA(dest, "C:\\one/"), /* Vista */
       "Expected \"C:\\one/.\" or \"C:\\one/\", got \"%s\"\n", dest);

    /* try relative forward slashes */
    lstrcpyA(dest, "test");
    SetLastError(0xdeadbeef);
    res = PathCanonicalizeA(dest, "../../one/two/");
    ok(res, "Expected success\n");
    ok(GetLastError() == 0xdeadbeef, "Expected 0xdeadbeef, got %ld\n", GetLastError());
    ok(!lstrcmpA(dest, "../../one/two/"), "Expected ../../one/two/, got %s\n", dest);

    /* try relative forward slashes */
    lstrcpyA(dest, "test");
    SetLastError(0xdeadbeef);
    res = PathCanonicalizeA(dest, "../../one/two/\\*");
    ok(res, "Expected success\n");
    ok(GetLastError() == 0xdeadbeef, "Expected 0xdeadbeef, got %ld\n", GetLastError());
    ok(!lstrcmpA(dest, "../../one/two/\\*"), "Expected ../../one/two/\\*, got %s\n", dest);

    /* try forward slashes with change dirs
     * NOTE: if there is a forward slash in between two backslashes,
     * everything in between the two backslashes is considered on dir
     */
    lstrcpyA(dest, "test");
    SetLastError(0xdeadbeef);
    res = PathCanonicalizeA(dest, "C:\\one/.\\..\\two/three\\..\\four/.five");
    ok(res, "Expected success\n");
    ok(GetLastError() == 0xdeadbeef, "Expected 0xdeadbeef, got %ld\n", GetLastError());
    ok(!lstrcmpA(dest, "C:\\four/.five"), "Expected C:\\four/.five, got %s\n", dest);

    /* try src is too long */
    memset(too_long, 'a', LONG_LEN);
    too_long[LONG_LEN - 1] = '\0';
    lstrcpyA(dest, "test");
    SetLastError(0xdeadbeef);
    res = PathCanonicalizeA(dest, too_long);
    ok(!res ||
       broken(res), /* Win95, some W2K and XP-SP1 */
       "Expected failure\n");
    todo_wine
    {
        ok(GetLastError() == 0xdeadbeef || GetLastError() == ERROR_FILENAME_EXCED_RANGE /* Vista */,
        "Expected 0xdeadbeef or ERROR_FILENAME_EXCED_RANGE, got %ld\n", GetLastError());
    }
    ok(lstrlenA(too_long) == LONG_LEN - 1, "Expected length LONG_LEN - 1, got %i\n", lstrlenA(too_long));

    test_PathCanonicalizeW();
}

static void test_PathIsLFNFileSpec(void)
{
    static const struct
    {
        LPCSTR name_a;
        LPCWSTR name_w;
        BOOL expect_a, expect_w;
    } cases[] =
    {
        {"abcdefgh.txt", L"abcdefgh.txt", FALSE, FALSE},
        {"abcdefghi.txt", L"abcdefghi.txt", TRUE, TRUE},
        {"notes.text", L"notes.text", TRUE, TRUE},
        {"notes", L"notes", FALSE, FALSE},
    };
    unsigned int i;

    for (i = 0; i < ARRAY_SIZE(cases); i++)
    {
        BOOL result_a = PathIsLFNFileSpecA(cases[i].name_a);
        BOOL result_w = PathIsLFNFileSpecW(cases[i].name_w);

        ok(!!result_a == cases[i].expect_a, "Case %u, got ANSI result %d, expected %d.\n",
           i, result_a, cases[i].expect_a);
        ok(!!result_w == cases[i].expect_w, "Case %u, got Unicode result %d, expected %d.\n",
           i, result_w, cases[i].expect_w);
    }
}

static void test_PathFindExtensionA(void)
{
    LPSTR ext;
    char path[MAX_PATH];
    char too_long[LONG_LEN];

    /* try a NULL path */
    SetLastError(0xdeadbeef);
    ext = PathFindExtensionA(NULL);
    ok(ext == NULL, "Expected NULL, got %p\n", ext);
    ok(GetLastError() == 0xdeadbeef, "Expected 0xdeadbeef, got %ld\n", GetLastError());

    /* try an empty path */
    path[0] = '\0';
    SetLastError(0xdeadbeef);
    ext = PathFindExtensionA(path);
    ok(ext == path, "Expected ext == path, got %p\n", ext);
    ok(!ext[0], "Expected length 0, got %i\n", lstrlenA(ext));
    ok(GetLastError() == 0xdeadbeef, "Expected 0xdeadbeef, got %ld\n", GetLastError());

    /* try a path without an extension */
    lstrcpyA(path, "file");
    SetLastError(0xdeadbeef);
    ext = PathFindExtensionA(path);
    ok(ext == path + lstrlenA(path), "Expected ext == path, got %p\n", ext);
    ok(!ext[0], "Expected length 0, got %i\n", lstrlenA(ext));
    ok(GetLastError() == 0xdeadbeef, "Expected 0xdeadbeef, got %ld\n", GetLastError());

    /* try a path with an extension */
    lstrcpyA(path, "file.txt");
    SetLastError(0xdeadbeef);
    ext = PathFindExtensionA(path);
    ok(ext == path + lstrlenA("file"),
       "Expected ext == path + lstrlenA(\"file\"), got %p\n", ext);
    ok(!lstrcmpA(ext, ".txt"), "Expected .txt, got %s\n", ext);
    ok(GetLastError() == 0xdeadbeef, "Expected 0xdeadbeef, got %ld\n", GetLastError());

    /* try a path with two extensions */
    lstrcpyA(path, "file.txt.doc");
    SetLastError(0xdeadbeef);
    ext = PathFindExtensionA(path);
    ok(ext == path + lstrlenA("file.txt"),
       "Expected ext == path + lstrlenA(\"file.txt\"), got %p\n", ext);
    ok(!lstrcmpA(ext, ".doc"), "Expected .txt, got %s\n", ext);
    ok(GetLastError() == 0xdeadbeef, "Expected 0xdeadbeef, got %ld\n", GetLastError());

    /* try a path longer than MAX_PATH without an extension*/
    memset(too_long, 'a', LONG_LEN);
    too_long[LONG_LEN - 1] = '\0';
    SetLastError(0xdeadbeef);
    ext = PathFindExtensionA(too_long);
    ok(ext == too_long + LONG_LEN - 1, "Expected ext == too_long + LONG_LEN - 1, got %p\n", ext);
    ok(GetLastError() == 0xdeadbeef, "Expected 0xdeadbeef, got %ld\n", GetLastError());

    /* try a path longer than MAX_PATH with an extension*/
    memset(too_long, 'a', LONG_LEN);
    too_long[LONG_LEN - 1] = '\0';
    lstrcpyA(too_long + 300, ".abcde");
    too_long[lstrlenA(too_long)] = 'a';
    SetLastError(0xdeadbeef);
    ext = PathFindExtensionA(too_long);
    ok(ext == too_long + 300, "Expected ext == too_long + 300, got %p\n", ext);
    ok(lstrlenA(ext) == LONG_LEN - 301, "Expected LONG_LEN - 301, got %i\n", lstrlenA(ext));
    ok(GetLastError() == 0xdeadbeef, "Expected 0xdeadbeef, got %ld\n", GetLastError());
}

static void test_PathIsUNCServerShare(void)
{
    static const struct
    {
        const char *ansi;
        const WCHAR *wide;
        BOOL expect;
    } cases[] =
    {
        {"\\\\server\\share", L"\\\\server\\share", TRUE},
        {"\\\\server\\share\\folder", L"\\\\server\\share\\folder", FALSE},
        {"\\\\server\\share\\", L"\\\\server\\share\\", FALSE},
        {"\\\\server", L"\\\\server", FALSE},
    };
    unsigned int i;

    for (i = 0; i < ARRAY_SIZE(cases); i++)
    {
        ok(PathIsUNCServerShareA(cases[i].ansi) == cases[i].expect,
           "Unexpected PathIsUNCServerShareA result for %s.\n", cases[i].ansi);
        ok(PathIsUNCServerShareW(cases[i].wide) == cases[i].expect,
           "Unexpected PathIsUNCServerShareW result for %s.\n", cases[i].ansi);
    }
}

static void test_PathBuildRootA(void)
{
    LPSTR root;
    char path[10];
    char root_expected[26][4];
    char drive;
    int j;

    /* set up the expected paths */
    for (drive = 'A'; drive <= 'Z'; drive++)
        sprintf(root_expected[drive - 'A'], "%c:\\", drive);

    /* test the expected values */
    for (j = 0; j < 26; j++)
    {
        SetLastError(0xdeadbeef);
        lstrcpyA(path, "aaaaaaaaa");
        root = PathBuildRootA(path, j);
        ok(root == path, "Expected root == path, got %p\n", root);
        ok(!lstrcmpA(root, root_expected[j]), "Expected %s, got %s\n", root_expected[j], root);
        ok(GetLastError() == 0xdeadbeef, "Expected 0xdeadbeef, got %ld\n", GetLastError());
    }

    /* test a negative drive number */
    SetLastError(0xdeadbeef);
    lstrcpyA(path, "aaaaaaaaa");
    root = PathBuildRootA(path, -1);
    ok(root == path, "Expected root == path, got %p\n", root);
    ok(!lstrcmpA(path, "aaaaaaaaa") || !path[0], /* Vista */
       "Expected aaaaaaaaa or empty string, got %s\n", path);
    ok(GetLastError() == 0xdeadbeef, "Expected 0xdeadbeef, got %ld\n", GetLastError());

    /* test a drive number greater than 25 */
    SetLastError(0xdeadbeef);
    lstrcpyA(path, "aaaaaaaaa");
    root = PathBuildRootA(path, 26);
    ok(root == path, "Expected root == path, got %p\n", root);
    ok(!lstrcmpA(path, "aaaaaaaaa") || !path[0], /* Vista */
       "Expected aaaaaaaaa or empty string, got %s\n", path);
    ok(GetLastError() == 0xdeadbeef, "Expected 0xdeadbeef, got %ld\n", GetLastError());

    /* length of path is less than 4 */
    SetLastError(0xdeadbeef);
    lstrcpyA(path, "aa");
    root = PathBuildRootA(path, 0);
    ok(root == path, "Expected root == path, got %p\n", root);
    ok(!lstrcmpA(path, "A:\\"), "Expected A:\\, got %s\n", path);
    ok(GetLastError() == 0xdeadbeef, "Expected 0xdeadbeef, got %ld\n", GetLastError());

    /* path is NULL */
    SetLastError(0xdeadbeef);
    root = PathBuildRootA(NULL, 0);
    ok(root == NULL, "Expected root == NULL, got %p\n", root);
    ok(GetLastError() == 0xdeadbeef, "Expected 0xdeadbeef, got %ld\n", GetLastError());
}

static void test_PathRelativePathTo(void)
{
    static const struct
    {
        const char *from_a, *to_a;
        const WCHAR *from_w, *to_w;
        DWORD from_attributes;
        BOOL success_a, success_w;
        const char *expected_a;
        const WCHAR *expected_w;
    } cases[] =
    {
        {"C:\\a", "C:\\a\\file.txt", L"C:\\a", L"C:\\a\\file.txt", FILE_ATTRIBUTE_DIRECTORY, TRUE, TRUE, ".\\file.txt", L".\\file.txt"},
        {"C:\\a", "C:\\b\\file.txt", L"C:\\a", L"C:\\b\\file.txt", FILE_ATTRIBUTE_DIRECTORY, TRUE, TRUE, "..\\b\\file.txt", L"..\\b\\file.txt"},
        {"C:\\a\\old.txt", "C:\\a\\file.txt", L"C:\\a\\old.txt", L"C:\\a\\file.txt", FILE_ATTRIBUTE_NORMAL, TRUE, TRUE, ".\\file.txt", L".\\file.txt"},
        {"C:\\a", "D:\\b\\file.txt", L"C:\\a", L"D:\\b\\file.txt", FILE_ATTRIBUTE_DIRECTORY, FALSE, FALSE, "", L""},
    };
    unsigned int i;

    for (i = 0; i < ARRAY_SIZE(cases); i++)
    {
        CHAR ansi[MAX_PATH] = {0};
        WCHAR wide[MAX_PATH] = {0};
        BOOL result_a, result_w;

        result_a = PathRelativePathToA(ansi, cases[i].from_a, cases[i].from_attributes, cases[i].to_a, FILE_ATTRIBUTE_NORMAL);
        result_w = PathRelativePathToW(wide, cases[i].from_w, cases[i].from_attributes, cases[i].to_w, FILE_ATTRIBUTE_NORMAL);
        ok(!!result_a == cases[i].success_a && (!result_a || !lstrcmpA(ansi, cases[i].expected_a)),
           "Unexpected PathRelativePathToA result for %s to %s.\n", cases[i].from_a, cases[i].to_a);
        ok(!!result_w == cases[i].success_w && (!result_w || !lstrcmpW(wide, cases[i].expected_w)),
           "Unexpected PathRelativePathToW result for %s to %s.\n", cases[i].from_a, cases[i].to_a);
    }
}

static void test_PathCommonPrefixA(void)
{
    char path1[MAX_PATH], path2[MAX_PATH];
    char out[MAX_PATH];
    int count;

    /* test NULL path1 */
    SetLastError(0xdeadbeef);
    lstrcpyA(path2, "C:\\");
    lstrcpyA(out, "aaa");
    count = PathCommonPrefixA(NULL, path2, out);
    ok(count == 0, "Expected 0, got %i\n", count);
    todo_wine
    {
        ok(!lstrcmpA(out, "aaa"), "Expected aaa, got %s\n", out);
    }
    ok(!lstrcmpA(path2, "C:\\"), "Expected C:\\, got %s\n", path2);
    ok(GetLastError() == 0xdeadbeef, "Expected 0xdeadbeef, got %ld\n", GetLastError());

    /* test NULL path2 */
    SetLastError(0xdeadbeef);
    lstrcpyA(path1, "C:\\");
    lstrcpyA(out, "aaa");
    count = PathCommonPrefixA(path1, NULL, out);
    ok(count == 0, "Expected 0, got %i\n", count);
    todo_wine
    {
        ok(!lstrcmpA(out, "aaa"), "Expected aaa, got %s\n", out);
    }
    ok(!lstrcmpA(path1, "C:\\"), "Expected C:\\, got %s\n", path1);
    ok(GetLastError() == 0xdeadbeef, "Expected 0xdeadbeef, got %ld\n", GetLastError());

    /* test empty path1 */
    SetLastError(0xdeadbeef);
    path1[0] = '\0';
    lstrcpyA(path2, "C:\\");
    lstrcpyA(out, "aaa");
    count = PathCommonPrefixA(path1, path2, out);
    ok(count == 0, "Expected 0, got %i\n", count);
    ok(!out[0], "Expected 0 length out, got %i\n", lstrlenA(out));
    ok(!path1[0], "Expected 0 length path1, got %i\n", lstrlenA(path1));
    ok(!lstrcmpA(path2, "C:\\"), "Expected C:\\, got %s\n", path2);
    ok(GetLastError() == 0xdeadbeef, "Expected 0xdeadbeef, got %ld\n", GetLastError());

    /* test empty path1 */
    SetLastError(0xdeadbeef);
    path2[0] = '\0';
    lstrcpyA(path1, "C:\\");
    lstrcpyA(out, "aaa");
    count = PathCommonPrefixA(path1, path2, out);
    ok(count == 0, "Expected 0, got %i\n", count);
    ok(!out[0], "Expected 0 length out, got %i\n", lstrlenA(out));
    ok(!path2[0], "Expected 0 length path2, got %i\n", lstrlenA(path2));
    ok(!lstrcmpA(path1, "C:\\"), "Expected C:\\, got %s\n", path1);
    ok(GetLastError() == 0xdeadbeef, "Expected 0xdeadbeef, got %ld\n", GetLastError());

    /* paths are legit, out is NULL */
    SetLastError(0xdeadbeef);
    lstrcpyA(path1, "C:\\");
    lstrcpyA(path2, "C:\\");
    count = PathCommonPrefixA(path1, path2, NULL);
    ok(count == 3, "Expected 3, got %i\n", count);
    ok(!lstrcmpA(path1, "C:\\"), "Expected C:\\, got %s\n", path1);
    ok(!lstrcmpA(path2, "C:\\"), "Expected C:\\, got %s\n", path2);
    ok(GetLastError() == 0xdeadbeef, "Expected 0xdeadbeef, got %ld\n", GetLastError());

    /* all parameters legit */
    SetLastError(0xdeadbeef);
    lstrcpyA(path1, "C:\\");
    lstrcpyA(path2, "C:\\");
    lstrcpyA(out, "aaa");
    count = PathCommonPrefixA(path1, path2, out);
    ok(count == 3, "Expected 3, got %i\n", count);
    ok(!lstrcmpA(path1, "C:\\"), "Expected C:\\, got %s\n", path1);
    ok(!lstrcmpA(path2, "C:\\"), "Expected C:\\, got %s\n", path2);
    ok(!lstrcmpA(out, "C:\\"), "Expected C:\\, got %s\n", out);
    ok(GetLastError() == 0xdeadbeef, "Expected 0xdeadbeef, got %ld\n", GetLastError());

    /* path1 and path2 not the same, but common prefix */
    SetLastError(0xdeadbeef);
    lstrcpyA(path1, "C:\\one\\two");
    lstrcpyA(path2, "C:\\one\\three");
    lstrcpyA(out, "aaa");
    count = PathCommonPrefixA(path1, path2, out);
    ok(count == 6, "Expected 6, got %i\n", count);
    ok(!lstrcmpA(path1, "C:\\one\\two"), "Expected C:\\one\\two, got %s\n", path1);
    ok(!lstrcmpA(path2, "C:\\one\\three"), "Expected C:\\one\\three, got %s\n", path2);
    ok(!lstrcmpA(out, "C:\\one"), "Expected C:\\one, got %s\n", out);
    ok(GetLastError() == 0xdeadbeef, "Expected 0xdeadbeef, got %ld\n", GetLastError());

    /* try . prefix */
    SetLastError(0xdeadbeef);
    lstrcpyA(path1, "one\\.two");
    lstrcpyA(path2, "one\\.three");
    lstrcpyA(out, "aaa");
    count = PathCommonPrefixA(path1, path2, out);
    ok(count == 3, "Expected 3, got %i\n", count);
    ok(!lstrcmpA(path1, "one\\.two"), "Expected one\\.two, got %s\n", path1);
    ok(!lstrcmpA(path2, "one\\.three"), "Expected one\\.three, got %s\n", path2);
    ok(!lstrcmpA(out, "one"), "Expected one, got %s\n", out);
    ok(GetLastError() == 0xdeadbeef, "Expected 0xdeadbeef, got %ld\n", GetLastError());

    /* try .. prefix */
    SetLastError(0xdeadbeef);
    lstrcpyA(path1, "one\\..two");
    lstrcpyA(path2, "one\\..three");
    lstrcpyA(out, "aaa");
    count = PathCommonPrefixA(path1, path2, out);
    ok(count == 3, "Expected 3, got %i\n", count);
    ok(!lstrcmpA(path1, "one\\..two"), "Expected one\\..two, got %s\n", path1);
    ok(!lstrcmpA(path2, "one\\..three"), "Expected one\\..three, got %s\n", path2);
    ok(!lstrcmpA(out, "one"), "Expected one, got %s\n", out);
    ok(GetLastError() == 0xdeadbeef, "Expected 0xdeadbeef, got %ld\n", GetLastError());

    /* try ... prefix */
    SetLastError(0xdeadbeef);
    lstrcpyA(path1, "one\\...two");
    lstrcpyA(path2, "one\\...three");
    lstrcpyA(out, "aaa");
    count = PathCommonPrefixA(path1, path2, out);
    ok(count == 3, "Expected 3, got %i\n", count);
    ok(!lstrcmpA(path1, "one\\...two"), "Expected one\\...two, got %s\n", path1);
    ok(!lstrcmpA(path2, "one\\...three"), "Expected one\\...three, got %s\n", path2);
    ok(!lstrcmpA(out, "one"), "Expected one, got %s\n", out);
    ok(GetLastError() == 0xdeadbeef, "Expected 0xdeadbeef, got %ld\n", GetLastError());

    /* try .\ prefix */
    SetLastError(0xdeadbeef);
    lstrcpyA(path1, "one\\.\\two");
    lstrcpyA(path2, "one\\.\\three");
    lstrcpyA(out, "aaa");
    count = PathCommonPrefixA(path1, path2, out);
    ok(count == 5, "Expected 5, got %i\n", count);
    ok(!lstrcmpA(path1, "one\\.\\two"), "Expected one\\.\\two, got %s\n", path1);
    ok(!lstrcmpA(path2, "one\\.\\three"), "Expected one\\.\\three, got %s\n", path2);
    ok(!lstrcmpA(out, "one\\."), "Expected one\\., got %s\n", out);
    ok(GetLastError() == 0xdeadbeef, "Expected 0xdeadbeef, got %ld\n", GetLastError());

    /* try ..\ prefix */
    SetLastError(0xdeadbeef);
    lstrcpyA(path1, "one\\..\\two");
    lstrcpyA(path2, "one\\..\\three");
    lstrcpyA(out, "aaa");
    count = PathCommonPrefixA(path1, path2, out);
    ok(count == 6, "Expected 6, got %i\n", count);
    ok(!lstrcmpA(path1, "one\\..\\two"), "Expected one\\..\\two, got %s\n", path1);
    ok(!lstrcmpA(path2, "one\\..\\three"), "Expected one\\..\\three, got %s\n", path2);
    ok(!lstrcmpA(out, "one\\.."), "Expected one\\.., got %s\n", out);
    ok(GetLastError() == 0xdeadbeef, "Expected 0xdeadbeef, got %ld\n", GetLastError());

    /* try ...\\ prefix */
    SetLastError(0xdeadbeef);
    lstrcpyA(path1, "one\\...\\two");
    lstrcpyA(path2, "one\\...\\three");
    lstrcpyA(out, "aaa");
    count = PathCommonPrefixA(path1, path2, out);
    ok(count == 7, "Expected 7, got %i\n", count);
    ok(!lstrcmpA(path1, "one\\...\\two"), "Expected one\\...\\two, got %s\n", path1);
    ok(!lstrcmpA(path2, "one\\...\\three"), "Expected one\\...\\three, got %s\n", path2);
    ok(!lstrcmpA(out, "one\\..."), "Expected one\\..., got %s\n", out);
    ok(GetLastError() == 0xdeadbeef, "Expected 0xdeadbeef, got %ld\n", GetLastError());

    /* try prefix that is not an msdn labeled prefix type */
    SetLastError(0xdeadbeef);
    lstrcpyA(path1, "same");
    lstrcpyA(path2, "same");
    lstrcpyA(out, "aaa");
    count = PathCommonPrefixA(path1, path2, out);
    ok(count == 4, "Expected 4, got %i\n", count);
    ok(!lstrcmpA(path1, "same"), "Expected same, got %s\n", path1);
    ok(!lstrcmpA(path2, "same"), "Expected same, got %s\n", path2);
    ok(!lstrcmpA(out, "same"), "Expected same, got %s\n", out);
    ok(GetLastError() == 0xdeadbeef, "Expected 0xdeadbeef, got %ld\n", GetLastError());

    /* try . after directory */
    SetLastError(0xdeadbeef);
    lstrcpyA(path1, "one\\mid.\\two");
    lstrcpyA(path2, "one\\mid.\\three");
    lstrcpyA(out, "aaa");
    count = PathCommonPrefixA(path1, path2, out);
    ok(count == 8, "Expected 8, got %i\n", count);
    ok(!lstrcmpA(path1, "one\\mid.\\two"), "Expected one\\mid.\\two, got %s\n", path1);
    ok(!lstrcmpA(path2, "one\\mid.\\three"), "Expected one\\mid.\\three, got %s\n", path2);
    ok(!lstrcmpA(out, "one\\mid."), "Expected one\\mid., got %s\n", out);
    ok(GetLastError() == 0xdeadbeef, "Expected 0xdeadbeef, got %ld\n", GetLastError());

    /* try . in the middle of a directory */
    SetLastError(0xdeadbeef);
    lstrcpyA(path1, "one\\mid.end\\two");
    lstrcpyA(path2, "one\\mid.end\\three");
    lstrcpyA(out, "aaa");
    count = PathCommonPrefixA(path1, path2, out);
    ok(count == 11, "Expected 11, got %i\n", count);
    ok(!lstrcmpA(path1, "one\\mid.end\\two"), "Expected one\\mid.end\\two, got %s\n", path1);
    ok(!lstrcmpA(path2, "one\\mid.end\\three"), "Expected one\\mid.end\\three, got %s\n", path2);
    ok(!lstrcmpA(out, "one\\mid.end"), "Expected one\\mid.end, got %s\n", out);
    ok(GetLastError() == 0xdeadbeef, "Expected 0xdeadbeef, got %ld\n", GetLastError());

    /* try comparing a .. with the expanded path */
    SetLastError(0xdeadbeef);
    lstrcpyA(path1, "one\\..\\two");
    lstrcpyA(path2, "two");
    lstrcpyA(out, "aaa");
    count = PathCommonPrefixA(path1, path2, out);
    ok(count == 0, "Expected 0, got %i\n", count);
    ok(!lstrcmpA(path1, "one\\..\\two"), "Expected one\\..\\two, got %s\n", path1);
    ok(!lstrcmpA(path2, "two"), "Expected two, got %s\n", path2);
    ok(!out[0], "Expected 0 length out, got %i\n", lstrlenA(out));
    ok(GetLastError() == 0xdeadbeef, "Expected 0xdeadbeef, got %ld\n", GetLastError());
}

static void test_PathGetArgs(void)
{
    static const struct
    {
        const char *ansi;
        const WCHAR *wide;
        unsigned int offset;
    } cases[] =
    {
        {"tool.exe", L"tool.exe", 8},
        {"tool.exe /s", L"tool.exe /s", 9},
        {"\"C:\\Program Files\\tool.exe\" /quiet", L"\"C:\\Program Files\\tool.exe\" /quiet", 28},
        {"tool.exe   /s", L"tool.exe   /s", 11},
        {"tool.exe   ", L"tool.exe   ", 11},
        {"tool.exe\t/s", L"tool.exe\t/s", 11},
        {"tool.exe \t /s", L"tool.exe \t /s", 9},
        {"\"C:\\Program Files\\tool.exe\"   /quiet", L"\"C:\\Program Files\\tool.exe\"   /quiet", 30},
    };
    unsigned int i;

    for (i = 0; i < ARRAY_SIZE(cases); i++)
    {
        ok(PathGetArgsA(cases[i].ansi) == cases[i].ansi + cases[i].offset,
           "PathGetArgsA returned an unexpected position for %s.\n", cases[i].ansi);
        ok(PathGetArgsW(cases[i].wide) == cases[i].wide + cases[i].offset,
           "PathGetArgsW returned an unexpected position for %s.\n", cases[i].ansi);
    }
}

static void test_PathRemoveArgs(void)
{
    static const struct
    {
        const char *ansi;
        const WCHAR *wide;
        const char *expected;
        const WCHAR *expectedW;
    } cases[] =
    {
        {"tool.exe   /s", L"tool.exe   /s", "tool.exe", L"tool.exe"},
        {"tool.exe   ", L"tool.exe   ", "tool.exe", L"tool.exe"},
        {"\"C:\\Program Files\\tool.exe\"   /quiet", L"\"C:\\Program Files\\tool.exe\"   /quiet", "\"C:\\Program Files\\tool.exe\"", L"\"C:\\Program Files\\tool.exe\""},
        {"tool.exe /s", L"tool.exe /s", "tool.exe", L"tool.exe"},
    };
    unsigned int i;
    char ansi[MAX_PATH];
    WCHAR wide[MAX_PATH];

    for (i = 0; i < ARRAY_SIZE(cases); i++)
    {
        lstrcpyA(ansi, cases[i].ansi);
        lstrcpyW(wide, cases[i].wide);
        PathRemoveArgsA(ansi);
        PathRemoveArgsW(wide);
        ok(!strcmp(ansi, cases[i].expected), "PathRemoveArgsA returned %s for %s.\n",
           ansi, cases[i].ansi);
        ok(!lstrcmpW(wide, cases[i].expectedW), "PathRemoveArgsW returned %s for %s.\n",
           wine_dbgstr_w(wide), cases[i].ansi);
    }
}

static void test_PathUnquoteSpaces(void)
{
    int i;
    for (i = 0; i < ARRAY_SIZE(TEST_PATH_UNQUOTE_SPACES); i++)
    {
        char *path = strdup(TEST_PATH_UNQUOTE_SPACES[i].path);
        WCHAR *pathW = GetWideString(TEST_PATH_UNQUOTE_SPACES[i].path);
        WCHAR *resultW = GetWideString(TEST_PATH_UNQUOTE_SPACES[i].result);

        PathUnquoteSpacesA(path);
        ok(!strcmp(path, TEST_PATH_UNQUOTE_SPACES[i].result), "%s (A): got %s expected %s\n",
           TEST_PATH_UNQUOTE_SPACES[i].path, path,
           TEST_PATH_UNQUOTE_SPACES[i].result);

        PathUnquoteSpacesW(pathW);
        ok(!lstrcmpW(pathW, resultW), "%s (W): strings differ\n",
           TEST_PATH_UNQUOTE_SPACES[i].path);
        free(pathW);
        free(resultW);
        free(path);
    }
}

static void test_PathRenameExtension(void)
{
    static const struct
    {
        const char *ansi;
        const WCHAR *wide;
        const char *expected;
        const WCHAR *expected_w;
        BOOL success;
    } cases[] =
    {
        {"note", L"note", "note.log", L"note.log", TRUE},
        {"note.txt", L"note.txt", "note.log", L"note.log", TRUE},
        {"d.x\\n", L"d.x\\n", "d.x\\n.log", L"d.x\\n.log", TRUE},
        {"a.b.c", L"a.b.c", "a.b.log", L"a.b.log", TRUE},
    };
    unsigned int i;

    for (i = 0; i < ARRAY_SIZE(cases); i++)
    {
        CHAR ansi[MAX_PATH];
        WCHAR wide[MAX_PATH];
        BOOL result_a, result_w;

        lstrcpyA(ansi, cases[i].ansi);
        lstrcpyW(wide, cases[i].wide);
        result_a = PathRenameExtensionA(ansi, ".log");
        result_w = PathRenameExtensionW(wide, L".log");
        ok(!!result_a == cases[i].success && !lstrcmpA(ansi, cases[i].expected),
           "Unexpected PathRenameExtensionA result for %s.\n", cases[i].ansi);
        ok(!!result_w == cases[i].success && !lstrcmpW(wide, cases[i].expected_w),
           "Unexpected PathRenameExtensionW result for %s.\n", cases[i].ansi);
    }
}

static void test_PathGetDriveNumber(void)
{
    static const CHAR test1A[] = "a:\\test.file";
    static const CHAR test2A[] = "file:////b:\\test.file";
    static const CHAR test3A[] = "file:///c:\\test.file";
    static const CHAR test4A[] = "file:\\\\c:\\test.file";
    static const CHAR test5A[] = "\\\\?\\C:\\dir\\file.txt";
    static const WCHAR test1W[] =
        {'a',':','\\',0};
    static const WCHAR test5W[] =
        {'\\','\\','?','\\','C',':','\\','d','i','r','\\','f','i','l','e',0};
    int ret;

    SetLastError(0xdeadbeef);
    ret = PathGetDriveNumberA(NULL);
    ok(ret == -1, "got %d\n", ret);
    ok(GetLastError() == 0xdeadbeef, "got %ld\n", GetLastError());

    ret = PathGetDriveNumberA(test1A);
    ok(ret == 0, "got %d\n", ret);
    ret = PathGetDriveNumberW(test1W);
    ok(ret == 0, "got %d\n", ret);
    ret = PathGetDriveNumberA(test2A);
    ok(ret == -1, "got %d\n", ret);
    ret = PathGetDriveNumberA(test3A);
    ok(ret == -1, "got %d\n", ret);
    ret = PathGetDriveNumberA(test4A);
    ok(ret == -1, "got %d\n", ret);

    ret = PathGetDriveNumberA(test5A);
    ok(ret == -1, "got %d\n", ret);
    ret = PathGetDriveNumberW(test5W);
    ok(ret == 2 || broken(ret == -1) /* winxp */, "got = %d\n", ret);

    ret = PathGetDriveNumberA("Z:notes.txt");
    ok(ret == 25, "got %d\n", ret);
    ret = PathGetDriveNumberW(L"Z:notes.txt");
    ok(ret == 25, "got %d\n", ret);
    ret = PathGetDriveNumberA("1:notes.txt");
    ok(ret == -1, "got %d\n", ret);
    ret = PathGetDriveNumberW(L"1:notes.txt");
    ok(ret == -1, "got %d\n", ret);

    ret = PathGetDriveNumberA("\\\\?\\b:\\notes.txt");
    ok(ret == -1, "Expected no ANSI drive number, got %d\n", ret);
    ret = PathGetDriveNumberW(L"\\\\?\\b:\\notes.txt");
    ok(ret == 1, "Expected wide drive number 1, got %d\n", ret);
    ret = PathGetDriveNumberW(L"\\\\?\\1:\\notes.txt");
    ok(ret == -1, "Expected no wide drive number for a numeric prefix, got %d\n", ret);
}

static void test_PathIsRoot(void)
{
    static const struct
    {
        const char *ansi;
        const WCHAR *wide;
        BOOL expect;
    } cases[] =
    {
        {"C:\\", L"C:\\", TRUE},
        {"C:\\work", L"C:\\work", FALSE},
        {"\\\\server\\share", L"\\\\server\\share", TRUE},
        {"\\\\server\\share\\subdir", L"\\\\server\\share\\subdir", FALSE},
    };
    unsigned int i;

    for (i = 0; i < ARRAY_SIZE(cases); i++)
    {
        ok(PathIsRootA(cases[i].ansi) == cases[i].expect,
           "Unexpected PathIsRootA result for %s.\n", cases[i].ansi);
        ok(PathIsRootW(cases[i].wide) == cases[i].expect,
           "Unexpected PathIsRootW result for %s.\n", cases[i].ansi);
    }
}

static void test_PathUnExpandEnvStrings(void)
{
    static const WCHAR sysrootW[] = {'%','S','y','s','t','e','m','R','o','o','t','%',0};
    static const WCHAR sysdriveW[] = {'%','S','y','s','t','e','m','D','r','i','v','e','%',0};
    static const WCHAR nonpathW[] = {'p','a','t','h',0};
    static const WCHAR computernameW[] = {'C','O','M','P','U','T','E','R','N','A','M','E',0};
    static const char sysrootA[] = "%SystemRoot%";
    static const char sysdriveA[] = "%SystemDrive%";
    WCHAR pathW[MAX_PATH], buffW[MAX_PATH], sysdrvW[3], envvarW[30];
    char path[MAX_PATH], buff[MAX_PATH], sysdrvA[3], envvarA[30];
    BOOL ret;
    UINT len;

    if (!pPathUnExpandEnvStringsA || !pPathUnExpandEnvStringsW)
    {
        win_skip("PathUnExpandEnvStrings not available\n");
        return;
    }

    /* The value of ComputerName is not a path */
    ret = GetEnvironmentVariableA("COMPUTERNAME", envvarA, sizeof(envvarA));
    ok(ret, "got %d\n", ret);
    SetLastError(0xdeadbeef);
    ret = pPathUnExpandEnvStringsA(envvarA, buff, sizeof(buff));
    ok(!ret && GetLastError() == 0xdeadbeef, "got %d, error %ld\n", ret, GetLastError());

    ret = GetEnvironmentVariableW(computernameW, envvarW, ARRAY_SIZE(envvarW));
    ok(ret, "got %d\n", ret);
    SetLastError(0xdeadbeef);
    ret = pPathUnExpandEnvStringsW(envvarW, buffW, ARRAY_SIZE(buffW));
    ok(!ret && GetLastError() == 0xdeadbeef, "got %d, error %ld\n", ret, GetLastError());

    /* something that can't be represented with env var */
    strcpy(path, "somepath_name");
    strcpy(buff, "xx");
    SetLastError(0xdeadbeef);
    ret = pPathUnExpandEnvStringsA(path, buff, sizeof(buff));
    ok(!ret && GetLastError() == 0xdeadbeef, "got %d, error %ld\n", ret, GetLastError());
    ok(buff[0] == 'x', "wrong return string %s\n", buff);

    len = GetSystemDirectoryA(path, MAX_PATH);
    ok(len > 0, "failed to get sysdir\n");

    sysdrvA[0] = path[0];
    strcpy(&sysdrvA[1], ":");

    /* buffer size is not enough */
    strcpy(buff, "xx");
    SetLastError(0xdeadbeef);
    ret = pPathUnExpandEnvStringsA(path, buff, 5);
    ok(!ret && GetLastError() == 0xdeadbeef, "got %d\n", ret);
    ok(buff[0] == 'x', "wrong return string %s\n", buff);

    /* buffer size is enough to hold variable name only */
    strcpy(buff, "xx");
    SetLastError(0xdeadbeef);
    ret = pPathUnExpandEnvStringsA(path, buff, sizeof(sysrootA));
    ok(!ret && GetLastError() == 0xdeadbeef, "got %d, error %ld\n", ret, GetLastError());
    ok(buff[0] == 'x', "wrong return string %s\n", buff);

    /* enough size */
    buff[0] = 0;
    ret = pPathUnExpandEnvStringsA(path, buff, sizeof(buff));
    ok(ret, "got %d\n", ret);
    ok(!strncmp(buff, sysrootA, sizeof(sysrootA)-1), "wrong return string %s\n", buff);

    /* expanded value occurs multiple times */
    /* for drive C: it unexpands it like 'C:C:' -> '%SystemDrive%C:' */
    buff[0] = 0;
    strcpy(path, sysdrvA);
    strcat(path, sysdrvA);
    ret = pPathUnExpandEnvStringsA(path, buff, sizeof(buff));
    ok(ret, "got %d\n", ret);
    /* expected string */
    strcpy(path, sysdriveA);
    strcat(path, sysdrvA);
    ok(!strcmp(buff, path), "wrong unexpanded string %s, expected %s\n", buff, path);

    /* now with altered variable */
    ret = GetEnvironmentVariableA("SystemDrive", envvarA, sizeof(envvarA));
    ok(ret, "got %d\n", ret);

    ret = SetEnvironmentVariableA("SystemDrive", "WW");
    ok(ret, "got %d\n", ret);

    /* variables are not cached */
    strcpy(path, sysdrvA);
    strcat(path, sysdrvA);
    SetLastError(0xdeadbeef);
    ret = pPathUnExpandEnvStringsA(path, buff, sizeof(buff));
    ok(!ret && GetLastError() == 0xdeadbeef, "got %d, error %ld\n", ret, GetLastError());

    ret = SetEnvironmentVariableA("SystemDrive", envvarA);
    ok(ret, "got %d\n", ret);

    /* PathUnExpandEnvStringsW */

    /* something that can't be represented with env var */
    lstrcpyW(pathW, nonpathW);
    buffW[0] = 'x'; buffW[1] = 0;
    SetLastError(0xdeadbeef);
    ret = pPathUnExpandEnvStringsW(pathW, buffW, ARRAY_SIZE(buffW));
    ok(!ret && GetLastError() == 0xdeadbeef, "got %d, error %ld\n", ret, GetLastError());
    ok(buffW[0] == 'x', "wrong return string %s\n", wine_dbgstr_w(buffW));

    len = GetSystemDirectoryW(pathW, MAX_PATH);
    ok(len > 0, "failed to get sysdir\n");

    sysdrvW[0] = pathW[0];
    sysdrvW[1] = ':';
    sysdrvW[2] = 0;

    /* buffer size is not enough */
    buffW[0] = 'x'; buffW[1] = 0;
    SetLastError(0xdeadbeef);
    ret = pPathUnExpandEnvStringsW(pathW, buffW, 5);
    ok(!ret && GetLastError() == 0xdeadbeef, "got %d, error %ld\n", ret, GetLastError());
    ok(buffW[0] == 'x', "wrong return string %s\n", wine_dbgstr_w(buffW));

    /* buffer size is enough to hold variable name only */
    buffW[0] = 'x'; buffW[1] = 0;
    SetLastError(0xdeadbeef);
    ret = pPathUnExpandEnvStringsW(pathW, buffW, ARRAY_SIZE(sysrootW));
    ok(!ret && GetLastError() == 0xdeadbeef, "got %d, error %ld\n", ret, GetLastError());
    ok(buffW[0] == 'x', "wrong return string %s\n", wine_dbgstr_w(buffW));

    /* enough size */
    buffW[0] = 0;
    ret = pPathUnExpandEnvStringsW(pathW, buffW, ARRAY_SIZE(buffW));
    ok(ret, "got %d\n", ret);
    ok(!memcmp(buffW, sysrootW, sizeof(sysrootW) - sizeof(WCHAR)), "wrong return string %s\n", wine_dbgstr_w(buffW));

    /* expanded value occurs multiple times */
    /* for drive C: it unexpands it like 'C:C:' -> '%SystemDrive%C:' */
    buffW[0] = 0;
    lstrcpyW(pathW, sysdrvW);
    lstrcatW(pathW, sysdrvW);
    ret = pPathUnExpandEnvStringsW(pathW, buffW, ARRAY_SIZE(buffW));
    ok(ret, "got %d\n", ret);
    /* expected string */
    lstrcpyW(pathW, sysdriveW);
    lstrcatW(pathW, sysdrvW);
    ok(!lstrcmpW(buffW, pathW), "wrong unexpanded string %s, expected %s\n", wine_dbgstr_w(buffW), wine_dbgstr_w(pathW));
}

static const struct {
    const char *path;
    BOOL expect;
} test_path_is_relative[] = {
    {NULL, TRUE},
    {"\0", TRUE},
    {"test.txt", TRUE},
    {"\\\\folder\\test.txt", FALSE},
    {"file://folder/test.txt", TRUE},
    {"C:\\test.txt", FALSE},
    {"C:notes.txt", FALSE},
    {"\\notes.txt", FALSE},
    {"file:///C:/test.txt", TRUE}
};

static void test_PathQuoteSpaces(void)
{
    static const struct
    {
        const char *ansi;
        const WCHAR *wide;
        const char *ansi_expected;
        const WCHAR *wide_expected;
    } cases[] =
    {
        {"note.txt", L"note.txt", "note.txt", L"note.txt"},
        {"my note.txt", L"my note.txt", "\"my note.txt\"", L"\"my note.txt\""},
        {"C:\\dir\\note.txt", L"C:\\dir\\note.txt", "C:\\dir\\note.txt", L"C:\\dir\\note.txt"},
        {"C:\\my dir\\note.txt", L"C:\\my dir\\note.txt", "\"C:\\my dir\\note.txt\"", L"\"C:\\my dir\\note.txt\""},
    };
    unsigned int i;

    for (i = 0; i < ARRAY_SIZE(cases); i++)
    {
        CHAR ansi[MAX_PATH];
        WCHAR wide[MAX_PATH];

        lstrcpyA(ansi, cases[i].ansi);
        lstrcpyW(wide, cases[i].wide);
        PathQuoteSpacesA(ansi);
        PathQuoteSpacesW(wide);
        ok(!lstrcmpA(ansi, cases[i].ansi_expected),
           "Unexpected PathQuoteSpacesA result for %s.\n", cases[i].ansi);
        ok(!lstrcmpW(wide, cases[i].wide_expected),
           "Unexpected PathQuoteSpacesW result for %s.\n", cases[i].ansi);
    }
}

static void test_PathIsRelativeA(void)
{
    BOOL ret;
    int i, num;

    if (!pPathIsRelativeA) {
        win_skip("PathIsRelativeA not available\n");
        return;
    }

    num = ARRAY_SIZE(test_path_is_relative);
    for (i = 0; i < num; i++) {
        ret = pPathIsRelativeA(test_path_is_relative[i].path);
        ok(ret == test_path_is_relative[i].expect,
          "PathIsRelativeA(\"%s\") expects %d, got %d.\n",
          test_path_is_relative[i].path, test_path_is_relative[i].expect, ret);
    }
}

static void test_PathIsDirectoryEmpty(void)
{
    static const BOOL expected[] = {TRUE, FALSE, FALSE, FALSE};
    CHAR temp[MAX_PATH], dir[MAX_PATH], present[MAX_PATH], missing[MAX_PATH];
    WCHAR wide_dir[MAX_PATH], wide_present[MAX_PATH], wide_missing[MAX_PATH];
    const char *paths[] = {dir, dir, present, missing};
    const WCHAR *wide_paths[] = {wide_dir, wide_dir, wide_present, wide_missing};
    BOOL created = FALSE;
    DWORD length;
    unsigned int i;

    length = GetTempPathA(ARRAY_SIZE(temp), temp);
    if (!length || length >= ARRAY_SIZE(temp) || !GetTempFileNameA(temp, "lde", 0, dir))
    {
        win_skip("Could not reserve a temporary directory name.\n");
        return;
    }
    if (!DeleteFileA(dir))
    {
        win_skip("Could not release the temporary filename.\n");
        return;
    }
    if (lstrlenA(dir) + sizeof("\\missing.txt") > ARRAY_SIZE(present) || !CreateDirectoryA(dir, NULL))
    {
        win_skip("Could not create the temporary directory.\n");
        return;
    }
    lstrcpyA(missing, dir);
    lstrcatA(missing, "\\missing.txt");
    if (!MultiByteToWideChar(CP_ACP, 0, dir, -1, wide_dir, ARRAY_SIZE(wide_dir)) ||
        !MultiByteToWideChar(CP_ACP, 0, missing, -1, wide_missing, ARRAY_SIZE(wide_missing)))
    {
        win_skip("Could not convert the temporary paths.\n");
        goto cleanup;
    }

    for (i = 0; i < ARRAY_SIZE(expected); i++)
    {
        if (i == 1)
        {
            if (!GetTempFileNameA(dir, "lde", 0, present))
            {
                win_skip("Could not populate the temporary directory.\n");
                break;
            }
            created = TRUE;
            if (!MultiByteToWideChar(CP_ACP, 0, present, -1, wide_present, ARRAY_SIZE(wide_present)))
            {
                win_skip("Could not convert the temporary filename.\n");
                break;
            }
        }
        ok(!!PathIsDirectoryEmptyA(paths[i]) == expected[i],
           "Unexpected PathIsDirectoryEmptyA result for case %u.\n", i);
        ok(!!PathIsDirectoryEmptyW(wide_paths[i]) == expected[i],
           "Unexpected PathIsDirectoryEmptyW result for case %u.\n", i);
    }

cleanup:
    if (created && !DeleteFileA(present))
        trace("Could not delete the temporary file.\n");
    if (!RemoveDirectoryA(dir))
        trace("Could not remove the temporary directory.\n");
}

static void test_PathIsRelativeW(void)
{
    BOOL ret;
    int i, num;
    LPWSTR path;

    if (!pPathIsRelativeW) {
        win_skip("PathIsRelativeW not available\n");
        return;
    }

    num = ARRAY_SIZE(test_path_is_relative);
    for (i = 0; i < num; i++) {
        path = GetWideString(test_path_is_relative[i].path);

        ret = pPathIsRelativeW(path);
        ok(ret == test_path_is_relative[i].expect,
          "PathIsRelativeW(\"%s\") expects %d, got %d.\n",
          test_path_is_relative[i].path, test_path_is_relative[i].expect, ret);

        free(path);
    }
}

static void test_PathFindNextComponentWalkA(void)
{
    static const struct
    {
        const char *path;
        unsigned int offsets[4];
        unsigned int count;
    } cases[] =
    {
        {"Q:\\cfg\\leaf", {3, 7, 11}, 3},
        {"\\\\host\\share\\leaf", {2, 7, 13, 17}, 4},
    };
    unsigned int i, step;

    for (i = 0; i < ARRAY_SIZE(cases); ++i)
    {
        const char *current = cases[i].path;
        for (step = 0; step < cases[i].count; ++step)
        {
            const char *expected = cases[i].path + cases[i].offsets[step];
            current = PathFindNextComponentA(current);
            ok(current == expected, "PathFindNextComponentA case %u step %u returned %p, expected %p.\n",
               i, step, current, expected);
            if (current != expected)
                break;
        }
        if (step == cases[i].count)
            ok(!PathFindNextComponentA(current), "PathFindNextComponentA case %u did not stop at the terminator.\n", i);
    }
}

static void test_PathFindNextComponentWalkW(void)
{
    static const struct
    {
        const WCHAR *path;
        unsigned int offsets[4];
        unsigned int count;
    } cases[] =
    {
        {L"dir\\\x03b1\\\x03b2", {4, 6, 7}, 3},
        {L"\\\\\x03b1\\team\\\x03b2", {2, 4, 9, 10}, 4},
    };
    unsigned int i, step;

    for (i = 0; i < ARRAY_SIZE(cases); ++i)
    {
        const WCHAR *current = cases[i].path;
        for (step = 0; step < cases[i].count; ++step)
        {
            const WCHAR *expected = cases[i].path + cases[i].offsets[step];
            current = PathFindNextComponentW(current);
            ok(current == expected, "PathFindNextComponentW case %u step %u returned %p, expected %p.\n",
               i, step, current, expected);
            if (current != expected)
                break;
        }
        if (step == cases[i].count)
            ok(!PathFindNextComponentW(current), "PathFindNextComponentW case %u did not stop at the terminator.\n", i);
    }
}

static void test_PathFindNextComponent(void)
{
    static const struct
    {
        const char *ansi;
        const WCHAR *wide;
        unsigned int offset;
    } cases[] =
    {
        {"leaf", L"leaf", 4},
        {"one\\two", L"one\\two", 4},
        {"\\one\\two", L"\\one\\two", 1},
        {"one\\\\two", L"one\\\\two", 5},
    };
    unsigned int i;

    for (i = 0; i < ARRAY_SIZE(cases); i++)
    {
        ok(PathFindNextComponentA(cases[i].ansi) == cases[i].ansi + cases[i].offset,
           "PathFindNextComponentA returned an unexpected position for %s.\n", cases[i].ansi);
        ok(PathFindNextComponentW(cases[i].wide) == cases[i].wide + cases[i].offset,
           "PathFindNextComponentW returned an unexpected position for %s.\n", cases[i].ansi);
    }
}

static void test_PathStripPathA(void)
{
    const char const_path[] = "test";
    char path[] = "short//path\\file.txt";

    PathStripPathA(path);
    ok(!strcmp(path, "file.txt"), "path = %s\n", path);

    /* following test should not crash */
    /* LavView 2013 depends on that behaviour */
    PathStripPathA((char*)const_path);

    test_PathStripPathW();
}

static void test_PathIsUNC(void)
{
    static const struct
    {
        const char *ansi;
        const WCHAR *wide;
        BOOL expect;
    } cases[] =
    {
        {"\\\\server\\share", L"\\\\server\\share", TRUE},
        {"\\notes.txt", L"\\notes.txt", FALSE},
        {"C:\\notes.txt", L"C:\\notes.txt", FALSE},
        {"notes.txt", L"notes.txt", FALSE},
    };
    unsigned int i;

    for (i = 0; i < ARRAY_SIZE(cases); i++)
    {
        ok(PathIsUNCA(cases[i].ansi) == cases[i].expect,
           "Unexpected PathIsUNCA result for %s.\n", cases[i].ansi);
        ok(PathIsUNCW(cases[i].wide) == cases[i].expect,
           "Unexpected PathIsUNCW result for %s.\n", cases[i].ansi);
    }
}

static void test_PathUndecorate(void)
{
    static const struct {
        const WCHAR *path;
        const WCHAR *expect;
    } tests[] = {
        { L"c:\\test\\a[123]",          L"c:\\test\\a" },
        { L"c:\\test\\a[123].txt",      L"c:\\test\\a.txt" },
        { L"c:\\test\\a.txt[123]",      L"c:\\test\\a.txt[123]" },
        { L"c:\\test\\a[123a].txt",     L"c:\\test\\a[123a].txt" },
        { L"c:\\test\\a[a123].txt",     L"c:\\test\\a[a123].txt" },
        { L"c:\\test\\a[12\x0660].txt", L"c:\\test\\a[12\x0660].txt" },
        { L"c:\\test\\a[12]file",       L"c:\\test\\a[12]file" },
        { L"c:\\test[123]\\a",          L"c:\\test[123]\\a" },
        { L"c:\\test\\[123]",           L"c:\\test\\[123]" },
        { L"a[123]",                    L"a" },
        { L"a[]",                       L"a" },
        { L"[123]",                     L"[123]" }
    };
    char bufa[MAX_PATH], expect[MAX_PATH];
    WCHAR buf[MAX_PATH];
    unsigned i;

    for (i = 0; i < ARRAY_SIZE(tests); i++)
    {
        wcscpy(buf, tests[i].path);
        PathUndecorateW(buf);
        ok(!wcscmp(buf, tests[i].expect), "PathUndecorateW returned %s, expected %s\n",
           wine_dbgstr_w(buf), wine_dbgstr_w(tests[i].expect));

        WideCharToMultiByte(CP_ACP, WC_NO_BEST_FIT_CHARS, tests[i].path, -1, bufa, ARRAY_SIZE(bufa), "?", NULL);
        WideCharToMultiByte(CP_ACP, WC_NO_BEST_FIT_CHARS, tests[i].expect, -1, expect, ARRAY_SIZE(expect), "?", NULL);
        PathUndecorateA(bufa);
        ok(!strcmp(bufa, expect), "PathUndecorateA returned %s, expected %s\n", bufa, expect);
    }

    PathUndecorateA(NULL);
    PathUndecorateW(NULL);
}

static void test_PathIsUNCServer(void)
{
    static const struct
    {
        const char *ansi;
        const WCHAR *wide;
        BOOL expect;
    } cases[] =
    {
        {"\\\\server", L"\\\\server", TRUE},
        {"\\\\server\\share", L"\\\\server\\share", FALSE},
        {"\\\\server\\", L"\\\\server\\", FALSE},
        {"C:\\notes.txt", L"C:\\notes.txt", FALSE},
    };
    unsigned int i;

    for (i = 0; i < ARRAY_SIZE(cases); i++)
    {
        ok(PathIsUNCServerA(cases[i].ansi) == cases[i].expect,
           "Unexpected PathIsUNCServerA result for %s.\n", cases[i].ansi);
        ok(PathIsUNCServerW(cases[i].wide) == cases[i].expect,
           "Unexpected PathIsUNCServerW result for %s.\n", cases[i].ansi);
    }
}

static void test_PathRemoveBlanks(void)
{
    struct remove_blanks_test {
        const char* input;
        const char* expected;
    };
    struct remove_blanks_test tests[] = {
        {"", ""},
        {" ", ""},
        {"test", "test"},
        {" test", "test"},
        {"  test", "test"},
        {"test ", "test"},
        {"test  ", "test"},
        {" test  ", "test"},
        {"  test ", "test"}};
    char pathA[MAX_PATH];
    WCHAR pathW[MAX_PATH];
    int i, ret;
    const UINT CP_ASCII = 20127;

    PathRemoveBlanksW(NULL);
    PathRemoveBlanksA(NULL);

    for (i=0; i < ARRAY_SIZE(tests); i++)
    {
        strcpy(pathA, tests[i].input);
        PathRemoveBlanksA(pathA);
        ok(strcmp(pathA, tests[i].expected) == 0, "input string '%s', expected '%s', got '%s'\n",
            tests[i].input, tests[i].expected, pathA);

        ret = MultiByteToWideChar(CP_ASCII, MB_ERR_INVALID_CHARS, tests[i].input, -1, pathW, MAX_PATH);
        ok(ret != 0, "MultiByteToWideChar failed for '%s'\n", tests[i].input);

        PathRemoveBlanksW(pathW);

        ret = WideCharToMultiByte(CP_ASCII, 0, pathW, -1, pathA, MAX_PATH, NULL, NULL);
        ok(ret != 0, "WideCharToMultiByte failed for %s from test string '%s'\n", wine_dbgstr_w(pathW), tests[i].input);

        ok(strcmp(pathA, tests[i].expected) == 0, "input string '%s', expected '%s', got '%s'\n",
            tests[i].input, tests[i].expected, pathA);
    }
}

static void test_PathCommonPrefixW(void)
{
    static const struct
    {
        LPCWSTR first, second, prefix;
        int length;
    } cases[] =
    {
        {L"C:\\Projects\\a.txt", L"C:\\Projects\\b.txt", L"C:\\Projects", 11},
        {L"C:\\Project\\a.txt", L"C:\\Projects\\b.txt", L"C:\\", 3},
        {L"C:\\Donn\u00e9es\\a.txt", L"c:\\donn\u00e9es\\b.txt", L"C:\\Donn\u00e9es", 10},
        {L"C:\\Projects\\a.txt", L"D:\\Projects\\b.txt", L"", 0},
    };
    unsigned int i;

    for (i = 0; i < ARRAY_SIZE(cases); i++)
    {
        WCHAR prefix[MAX_PATH] = {0};
        int length = PathCommonPrefixW(cases[i].first, cases[i].second, prefix);

        ok(length == cases[i].length, "Case %u, got prefix length %d, expected %d.\n",
           i, length, cases[i].length);
        ok(!lstrcmpW(prefix, cases[i].prefix), "Case %u, got prefix %s, expected %s.\n",
           i, wine_dbgstr_w(prefix), wine_dbgstr_w(cases[i].prefix));
    }
}

START_TEST(path)
{
    HMODULE hShlwapi = GetModuleHandleA("shlwapi.dll");

    /* SHCreateStreamOnFileEx was introduced in shlwapi v6.0 */
    if(!GetProcAddress(hShlwapi, "SHCreateStreamOnFileEx")){
        win_skip("Too old shlwapi version\n");
        return;
    }

#ifdef __REACTOS__
    test_PathIsSystemFolderA();
#endif
    pPathCreateFromUrlA = (void*)GetProcAddress(hShlwapi, "PathCreateFromUrlA");
#ifdef __REACTOS__
    test_PathRemoveArgsA();
#endif
    pPathCreateFromUrlW = (void*)GetProcAddress(hShlwapi, "PathCreateFromUrlW");
#ifdef __REACTOS__
    test_PathIsContentTypeA();
#endif
    pPathCreateFromUrlAlloc = (void*)GetProcAddress(hShlwapi, "PathCreateFromUrlAlloc");
#ifdef __REACTOS__
    test_PathMatchSpecW();
#endif
    pPathCombineW = (void*)GetProcAddress(hShlwapi, "PathCombineW");
#ifdef __REACTOS__
    test_PathIsDirectoryW();
#endif
    pPathIsValidCharA = (void*)GetProcAddress(hShlwapi, (LPSTR)455);
#ifdef __REACTOS__
    test_PathIsContentTypeW();
#endif
    pPathIsValidCharW = (void*)GetProcAddress(hShlwapi, (LPSTR)456);
#ifdef __REACTOS__
    test_PathIsDirectoryA();
#endif
    pPathAppendA = (void*)GetProcAddress(hShlwapi, "PathAppendA");
#ifdef __REACTOS__
    test_PathIsSystemFolderW();
#endif
    pPathUnExpandEnvStringsA = (void*)GetProcAddress(hShlwapi, "PathUnExpandEnvStringsA");
#ifdef __REACTOS__
    test_PathIsNetworkPath();
#endif
    pPathUnExpandEnvStringsW = (void*)GetProcAddress(hShlwapi, "PathUnExpandEnvStringsW");
#ifdef __REACTOS__
    test_PathRemoveArgsW();
#endif
    pPathIsRelativeA = (void*)GetProcAddress(hShlwapi, "PathIsRelativeA");
    pPathIsRelativeW = (void*)GetProcAddress(hShlwapi, "PathIsRelativeW");

    test_PathStripToRoot();
    test_PathSearchAndQualify();
    test_PathCompactPathEx();
    test_PathCreateFromUrl();
    test_PathIsFileSpec();
    test_PathIsUrl();
#ifdef __REACTOS__
    test_PathIsURLW();
#endif

    test_PathIsSameRoot();
    test_PathAddBackslash();
    test_PathRemoveBackslash();
    test_PathMakePretty();
    test_PathFindFileName();
    test_PathMatchSpec();
    test_PathBuildRootBounds();

    test_PathFindSuffixArray();
    test_PathIsValidCharA();
    test_PathIsLFNFileSpec();
    test_PathIsValidCharW();
    test_PathGetCharType();

    test_PathRemoveExtension();
    test_PathCombineW();
    test_PathAddExtension();
    test_PathCombineA();
    test_PathRemoveFileSpec();
    test_PathAppendA();
    test_PathMatchSpecEx();
    test_PathCanonicalizeA();
    test_PathFindExtensionW();
    test_PathFindExtensionA();
    test_PathIsUNCServerShare();
    test_PathBuildRootA();
    test_PathRelativePathTo();
    test_PathCommonPrefixA();
    test_PathGetArgs();
    test_PathRemoveArgs();
    test_PathUnquoteSpaces();
    test_PathRenameExtension();
    test_PathGetDriveNumber();
    test_PathIsRoot();
    test_PathUnExpandEnvStrings();
    test_PathQuoteSpaces();
    test_PathIsRelativeA();
    test_PathIsDirectoryEmpty();
    test_PathIsRelativeW();
    test_PathFindNextComponent();
    test_PathFindNextComponentWalkA();
    test_PathFindNextComponentWalkW();
    test_PathStripPathA();
    test_PathIsUNC();
    test_PathUndecorate();
    test_PathIsUNCServer();
    test_PathRemoveBlanks();
    test_PathCommonPrefixW();
}
