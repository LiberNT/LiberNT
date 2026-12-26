/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Only read theme metadata for an existing style file
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#undef NDEBUG
#include <assert.h>
#include <stdio.h>
#include <wchar.h>

typedef void *LPVOID;
typedef int HANDLE, HRESULT, BOOL;
typedef unsigned int DWORD;
typedef wchar_t WCHAR;
typedef const WCHAR *LPCWSTR;
typedef BOOL (*EnumThemeProc)(LPVOID, LPCWSTR, LPCWSTR, LPCWSTR, LPVOID, LPVOID);
typedef struct { DWORD dwFileAttributes; LPCWSTR cFileName; } WIN32_FIND_DATAW;

#define WINAPI
#define MAX_PATH 260
#define INVALID_HANDLE_VALUE (-1)
#define FILE_ATTRIBUTE_DIRECTORY 16
#define INVALID_FILE_ATTRIBUTES (~0u)
#define E_POINTER (-1)
#define S_OK 0
#define SUCCEEDED(hr) ((hr) >= 0)
#define TRACE(...) ((void)0)
#define ARRAY_SIZE(a) (sizeof(a) / sizeof((a)[0]))
#define lstrlenW wcslen
#define lstrcpyW wcscpy
#define lstrcatW wcscat
#define wsprintfW(out, fmt, dir, name, stem) swprintf(out, MAX_PATH, L"%ls%ls\\%ls.msstyles", dir, name, stem)

static unsigned Index, Closed, Properties, Calls;
static const WIN32_FIND_DATAW Entries[] = {
    {16, L"."}, {16, L".."}, {0, L"file"}, {16, L"Missing"}, {16, L"Folder"},
    {16, L"Valid"}, {16, L"Unreadable"}, {16, L"Last"}
};

static HANDLE FindFirstFileW(LPCWSTR path, WIN32_FIND_DATAW *entry)
{
    assert(!wcscmp(path, L"Themes\\*.*"));
    Index = 0;
    *entry = Entries[Index];
    return 1;
}

static BOOL FindNextFileW(HANDLE handle, WIN32_FIND_DATAW *entry)
{
    assert(handle == 1);
    if (++Index == ARRAY_SIZE(Entries))
        return 0;
    *entry = Entries[Index];
    return 1;
}

static void FindClose(HANDLE handle)
{
    assert(handle == 1);
    ++Closed;
}

static DWORD GetFileAttributesW(LPCWSTR path)
{
    if (!wcscmp(path, L"Themes\\Missing\\Missing.msstyles"))
        return INVALID_FILE_ATTRIBUTES;
    if (!wcscmp(path, L"Themes\\Folder\\Folder.msstyles"))
        return FILE_ATTRIBUTE_DIRECTORY;
    return 0;
}

static HRESULT GetThemeDocumentationProperty(LPCWSTR path, LPCWSTR key, WCHAR *out, size_t count)
{
    ++Properties;
    if (GetFileAttributesW(path) != 0 || !wcscmp(Entries[Index].cFileName, L"Unreadable"))
        return -1;
    assert(count > wcslen(key));
    wcscpy(out, key);
    return S_OK;
}

#include "enum_themes.h"

static BOOL Report(LPVOID first, LPCWSTR path, LPCWSTR name, LPCWSTR tip, LPVOID last, LPVOID context)
{
    assert(!first && !last);
    assert(!wcscmp(name, L"displayname") && !wcscmp(tip, L"tooltip"));
    assert(!wcscmp(path, Calls ? L"Themes\\Last\\Last.msstyles" : L"Themes\\Valid\\Valid.msstyles"));
    ++Calls;
    return context != NULL;
}

int main(void)
{
    assert(EnumThemes(NULL, Report, NULL) == E_POINTER);
    assert(EnumThemes(L"Themes", NULL, NULL) == E_POINTER);
    assert(EnumThemes(L"Themes", Report, &Index) == S_OK);
    assert(Closed == 1 && Calls == 2);
    if (Properties != 5)
    {
        fprintf(stderr, "%u metadata reads, expected 5\n", Properties);
        return 1;
    }
    Calls = Properties = 0;
    assert(EnumThemes(L"Themes\\", Report, NULL) == S_OK);
    assert(Closed == 2 && Calls == 1 && Properties == 2);
    return 0;
}
