/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     CMD's MD creates the missing directories of a path and leaves the root of the path alone
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
#include <windef.h>
#include <winbase.h>
#include <hostcheck.h>

static PCWSTR Root;
static WCHAR Made[4][64];
static ULONG MadeCount, BadCalls;
static DWORD Error;

int WINAPI lstrlenW(LPCWSTR Text) { return (int)wcslen(Text); }
DWORD WINAPI GetLastError(VOID) { return Error; }

static BOOL Exists(PCWSTR Path)
{
    ULONG i;

    for (i = 0; i < MadeCount; i++)
        if (_wcsicmp(Made[i], Path) == 0)
            return TRUE;
    return _wcsicmp(Path, Root) == 0;
}

DWORD WINAPI GetFileAttributesW(LPCWSTR Path)
{
    return Exists(Path) ? FILE_ATTRIBUTE_DIRECTORY : INVALID_FILE_ATTRIBUTES;
}

BOOL WINAPI CreateDirectoryW(LPCWSTR Path, LPSECURITY_ATTRIBUTES Security)
{
    if (wcslen(Path) <= wcslen(Root))
    {
        BadCalls++;
        Error = _wcsicmp(Path, Root) == 0 ? ERROR_ACCESS_DENIED : ERROR_INVALID_NAME;
        return FALSE;
    }
    if (Exists(Path))
    {
        Error = ERROR_ALREADY_EXISTS;
        return FALSE;
    }
    wcscpy(Made[MadeCount++], Path);
    return TRUE;
}

#include "mkdir.h"

static void Check(PCWSTR Share, PCWSTR Path, PCWSTR First, PCWSTR Second)
{
    WCHAR Text[64];
    char Name[64];
    ULONG i, Expected = Second != NULL ? 2 : 1;
    BOOL Done;

    for (i = 0; Path[i] != 0; i++)
        Name[i] = (char)Path[i];
    Name[i] = 0;
    Root = Share;
    MadeCount = BadCalls = 0;
    wcscpy(Text, Path);
    Done = create_full_path(Text);
    HOST_CHECK_MSG(Done, "md %s: error %u", Name, Error);
    HOST_CHECK_MSG(MadeCount == Expected, "md %s made %u directories", Name, MadeCount);
    HOST_CHECK_MSG(MadeCount > 0 && wcscmp(Made[0], First) == 0, "md %s: the first directory", Name);
    if (Second != NULL)
        HOST_CHECK_MSG(MadeCount > 1 && wcscmp(Made[1], Second) == 0, "md %s: the second directory", Name);
    Done = create_full_path(Text);
    HOST_CHECK_MSG(!Done && Error == ERROR_ALREADY_EXISTS, "md %s again: error %u", Name, Error);
}

int main(void)
{
    Check(L"C:", L"C:\\a", L"C:\\a", NULL);
    Check(L"C:", L"C:\\a\\b\\", L"C:\\a", L"C:\\a\\b");
    Check(L"\\\\server\\share", L"\\\\server\\share\\a", L"\\\\server\\share\\a", NULL);
    HOST_CHECK(BadCalls == 0);
    Check(L"\\\\server\\share", L"\\\\server\\share\\a\\b", L"\\\\server\\share\\a", L"\\\\server\\share\\a\\b");
    HOST_CHECK(BadCalls == 0);
    Check(L"\\\\?\\C:", L"\\\\?\\C:\\a\\b", L"\\\\?\\C:\\a", L"\\\\?\\C:\\a\\b");
    HOST_CHECK(BadCalls == 0);
    Check(L"\\\\?\\UNC\\server\\share", L"\\\\?\\UNC\\server\\share\\a\\b", L"\\\\?\\UNC\\server\\share\\a",
          L"\\\\?\\UNC\\server\\share\\a\\b");
    HOST_CHECK(BadCalls == 0);
    return HOST_CHECK_DONE();
}
