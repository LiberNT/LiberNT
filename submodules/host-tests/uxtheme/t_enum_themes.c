/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Only read theme metadata for an existing style file
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "dll/win32/uxtheme/system.c"
#include <hostwine.h>
#include <hostkernel32.h>

static ULONG Position, Closed, Properties, Calls;
static const struct { DWORD Attributes; PCWSTR Name; } Entries[] =
{
    { FILE_ATTRIBUTE_DIRECTORY, L"." }, { FILE_ATTRIBUTE_DIRECTORY, L".." }, { 0, L"file" },
    { FILE_ATTRIBUTE_DIRECTORY, L"Missing" }, { FILE_ATTRIBUTE_DIRECTORY, L"Folder" },
    { FILE_ATTRIBUTE_DIRECTORY, L"Valid" }, { FILE_ATTRIBUTE_DIRECTORY, L"Unreadable" },
    { FILE_ATTRIBUTE_DIRECTORY, L"Last" }
};

static VOID
Fill(WIN32_FIND_DATAW *Entry)
{
    Entry->dwFileAttributes = Entries[Position].Attributes;
    wcscpy(Entry->cFileName, Entries[Position].Name);
}

HANDLE WINAPI
FindFirstFileW(LPCWSTR Path, LPWIN32_FIND_DATAW Entry)
{
    HOST_CHECK(!wcscmp(Path, L"Themes\\*.*"));
    Position = 0;
    Fill(Entry);
    return &Position;
}

BOOL WINAPI
FindNextFileW(HANDLE Search, LPWIN32_FIND_DATAW Entry)
{
    HOST_CHECK(Search == &Position);
    if (++Position == ARRAYSIZE(Entries))
        return FALSE;
    Fill(Entry);
    return TRUE;
}

BOOL WINAPI
FindClose(HANDLE Search)
{
    HOST_CHECK(Search == &Position);
    ++Closed;
    return TRUE;
}

DWORD WINAPI
GetFileAttributesW(LPCWSTR Path)
{
    if (!wcscmp(Path, L"Themes\\Missing\\Missing.msstyles"))
        return INVALID_FILE_ATTRIBUTES;
    if (!wcscmp(Path, L"Themes\\Folder\\Folder.msstyles"))
        return FILE_ATTRIBUTE_DIRECTORY;
    return 0;
}

HINSTANCE hDllInst;

int WINAPIV
wsprintfW(LPWSTR Text, LPCWSTR Format, ...)
{
    va_list Arguments;
    int Length;

    va_start(Arguments, Format);
    Length = _vsnwprintf(Text, MAX_PATH, Format, Arguments);
    va_end(Arguments);
    return Length;
}

static THEME_FILE File;

HRESULT
MSSTYLES_OpenThemeFile(LPCWSTR Path, LPCWSTR Color, LPCWSTR Size, PTHEME_FILE *Theme)
{
    ++Properties;
    if (GetFileAttributesW(Path) != 0 || !wcscmp(Entries[Position].Name, L"Unreadable"))
        return E_FAIL;
    *Theme = &File;
    return S_OK;
}

void MSSTYLES_CloseThemeFile(PTHEME_FILE Theme) { HOST_CHECK(Theme == &File); }

BOOL
MSSTYLES_LookupProperty(LPCWSTR Name, int *Primitive, int *Id)
{
    HOST_CHECK(!wcscmp(Name, L"displayname") || !wcscmp(Name, L"tooltip"));
    *Id = wcscmp(Name, L"tooltip") ? TMT_DISPLAYNAME : TMT_TOOLTIP;
    return TRUE;
}

int WINAPI
LoadStringW(HINSTANCE Module, UINT Id, LPWSTR Value, int Count)
{
    HOST_CHECK(Count > 11);
    wcscpy(Value, Id == 5000 ? L"displayname" : L"tooltip");
    return (int)wcslen(Value);
}

static BOOL CALLBACK
Report(LPVOID Reserved, LPCWSTR Path, LPCWSTR Name, LPCWSTR Tip, LPVOID Reserved2, LPVOID Context)
{
    HOST_CHECK(!Reserved && !Reserved2);
    HOST_CHECK(!wcscmp(Name, L"displayname") && !wcscmp(Tip, L"tooltip"));
    HOST_CHECK(!wcscmp(Path, Calls ? L"Themes\\Last\\Last.msstyles" : L"Themes\\Valid\\Valid.msstyles"));
    ++Calls;
    return Context != NULL;
}

int
main(void)
{
    HOST_CHECK(EnumThemes(NULL, Report, NULL) == E_POINTER);
    HOST_CHECK(EnumThemes(L"Themes", NULL, NULL) == E_POINTER);
    HOST_CHECK(EnumThemes(L"Themes", Report, &Position) == S_OK);
    HOST_CHECK(Closed == 1 && Calls == 2);
    HOST_CHECK_MSG(Properties == 5, "%u metadata reads, expected 5", (unsigned)Properties);
    Calls = Properties = 0;
    HOST_CHECK(EnumThemes(L"Themes\\", Report, NULL) == S_OK);
    HOST_CHECK(Closed == 2 && Calls == 1 && Properties == 2);
    return HOST_CHECK_DONE();
}
