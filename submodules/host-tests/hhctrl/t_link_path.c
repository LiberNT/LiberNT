/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A link to another help file whose name does not fit in a path names no file
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <wchar.h>
#include <strings.h>

#define wcsnicmp _wcsnicmp
#define stricmp strcasecmp

#include "dll/win32/hhctrl.ocx/chm.c"
#include <hostcheck.h>

LPWSTR WINAPI lstrcpyW(LPWSTR Target, LPCWSTR Source)
{
    LPWSTR Next = Target;

    while ((*Next++ = *Source++) != 0)
        ;
    return Target;
}

WCHAR *wcsdup(const WCHAR *Source)
{
    size_t Size = (wcslen(Source) + 1) * sizeof(WCHAR);

    return memcpy(malloc(Size), Source, Size);
}

LPWSTR WINAPI PathCombineW(LPWSTR Target, LPCWSTR Directory, LPCWSTR File)
{
    if (File[0] && File[1] == ':')
        Directory = L"";
    Target[0] = 0;
    if (wcslen(Directory) + (*Directory != 0) + wcslen(File) >= MAX_PATH)
        return NULL;
    if (*Directory)
        wcscat(wcscpy(Target, Directory), L"\\");
    return wcscat(Target, File);
}

static VOID Check(const WCHAR *Path, const WCHAR *File, const WCHAR *Index)
{
    ChmPath Result = { NULL, NULL };

    SetChmPath(&Result, L"C:\\help\\base.chm", Path);
    HOST_CHECK_MSG(!wcscmp(Result.chm_file, File), "a file name of %u characters", (unsigned)wcslen(Result.chm_file));
    HOST_CHECK(!wcscmp(Result.chm_index, Index));
    free(Result.chm_file);
    free(Result.chm_index);
}

static WCHAR *LongLink(WCHAR *Target, const WCHAR *Schema, const WCHAR *Directory, ULONG Length)
{
    WCHAR *Name = wcscpy(Target, Schema) + wcslen(Schema);
    ULONG Index = (ULONG)wcslen(Directory);

    wcscpy(Name, Directory);
    while (Index < Length)
        Name[Index++] = 'a';
    wcscpy(Name + Index, L"::/page.htm");
    return Target;
}

int main(void)
{
    WCHAR Link[1024], File[1024];

    Check(L"/page.htm", L"C:\\help\\base.chm", L"/page.htm");
    Check(L"other.chm::/page.htm", L"C:\\help\\other.chm", L"/page.htm");
    Check(L"MS-ITS:other.chm::/page.htm", L"C:\\help\\other.chm", L"/page.htm");
    Check(L"ms-its:D:\\other.chm::page.htm", L"D:\\other.chm", L"page.htm");
    Check(L"::/page.htm", L"C:\\help\\", L"/page.htm");

    LongLink(Link, L"", L"D:\\", MAX_PATH - 1);
    wcscpy(File, Link);
    File[MAX_PATH - 1] = 0;
    Check(Link, File, L"/page.htm");

    Check(LongLink(Link, L"", L"D:\\", MAX_PATH), L"", L"/page.htm");
    Check(LongLink(Link, L"ms-its:", L"", 700), L"", L"/page.htm");
    return HOST_CHECK_DONE();
}
