/*
 * PROJECT:         ReactOS Subst Command
 * LICENSE:         GPL - See COPYING in the top level directory
 * FILE:            base/system/subst/subst.c
 * PURPOSE:         Maps a path with a drive letter
 * PROGRAMMERS:     Sam Arun Raj
 *                  Peter Hater
 *                  Hermes Belusca-Maito
 * COPYRIGHT:       Copyright 2026 LiberNT
 */

#include <stdio.h>
#include <wchar.h>

#include <windef.h>
#include <winbase.h>
#include <strsafe.h>

#include <conutils.h>

#include "resource.h"

#define PATH_LENGTH 32768

static WCHAR Target[PATH_LENGTH];
static WCHAR FullPath[PATH_LENGTH];

static int
Fail(UINT Id, PCWSTR Parameter)
{
    ConResPrintf(StdOut, Id, Parameter);
    return 1;
}

static BOOL
IsDrive(PCWSTR Text)
{
    return Text[0] != UNICODE_NULL && Text[1] == L':' && Text[2] == UNICODE_NULL;
}

static PCWSTR
GetSubstitute(PCWSTR Drive)
{
    static const WCHAR Prefix[] = L"\\??\\";
    const size_t Length = ARRAYSIZE(Prefix) - 1;

    if (QueryDosDeviceW(Drive, Target, ARRAYSIZE(Target)) == 0 || wcsncmp(Target, Prefix, Length) != 0)
        return NULL;
    return Target + Length;
}

static int
ListSubstitutes(VOID)
{
    WCHAR Drive[] = L"A:";
    PCWSTR Path;

    for (; Drive[0] <= L'Z'; Drive[0]++)
    {
        Path = GetSubstitute(Drive);
        if (Path != NULL)
            ConPrintf(StdOut, L"%s\\: => %s%s\n", Drive, Path, IsDrive(Path) ? L"\\" : L"");
    }
    return 0;
}

static int
RemoveSubstitute(PWSTR Drive)
{
    if (!IsDrive(Drive) || GetSubstitute(Drive) == NULL || !DefineDosDeviceW(DDD_REMOVE_DEFINITION, Drive, NULL))
        return Fail(IDS_INVALID_PARAMETER2, Drive);
    return 0;
}

static int
AddSubstitute(PWSTR Drive, PCWSTR Path)
{
    DWORD Length, Attributes;

    if (!IsDrive(Drive))
        return Fail(IDS_INVALID_PARAMETER2, Drive);
    if (Path[0] == L'/' || IsDrive(Path))
        return Fail(IDS_INVALID_PARAMETER2, Path);
    if (GetSubstitute(Drive) != NULL)
        return Fail(IDS_DRIVE_ALREADY_SUBSTED, NULL);
    if (QueryDosDeviceW(Drive, Target, ARRAYSIZE(Target)) != 0 || GetLastError() != ERROR_FILE_NOT_FOUND)
        return Fail(IDS_INVALID_PARAMETER2, Drive);

    if (wcsncmp(Path, L"\\\\.\\", 4) == 0)
        Path += 4;
    Length = GetFullPathNameW(Path, ARRAYSIZE(FullPath), FullPath, NULL);
    if (Length == 0 || Length >= ARRAYSIZE(FullPath) || FullPath[1] != L':')
        return Fail(IDS_PATH_NOT_FOUND, Path);
    Attributes = GetFileAttributesW(FullPath);
    if (Attributes == INVALID_FILE_ATTRIBUTES || !(Attributes & FILE_ATTRIBUTE_DIRECTORY))
        return Fail(IDS_PATH_NOT_FOUND, Path);
    if (Length == 3)
        FullPath[2] = UNICODE_NULL;
    if (FAILED(StringCchPrintfW(Target, ARRAYSIZE(Target), L"\\??\\%s", FullPath)) ||
        !DefineDosDeviceW(DDD_RAW_TARGET_PATH, Drive, Target))
    {
        return Fail(IDS_INVALID_PARAMETER2, Drive);
    }
    return 0;
}

int
wmain(int argc, WCHAR *argv[])
{
    BOOL Remove = FALSE;
    int i;

    ConInitStdStreams();
    for (i = 1; i < argc; i++)
    {
        if (wcscmp(argv[i], L"/?") == 0)
        {
            ConResPuts(StdOut, IDS_USAGE);
            return 0;
        }
    }
    if (argc < 2)
        return ListSubstitutes();
    if (argc == 2)
        return Fail(IDS_INVALID_PARAMETER2, argv[1]);
    for (i = 1; i < argc; i++)
    {
        if (_wcsicmp(argv[i], L"/D") != 0)
            continue;
        if (argc > 3)
            return Fail(IDS_INCORRECT_PARAMETER_COUNT, argv[i]);
        Remove = TRUE;
        break;
    }
    if (argc > 3)
        return Fail(IDS_INCORRECT_PARAMETER_COUNT, argv[3]);
    if (Remove)
        return RemoveSubstitute(argv[i == 1 ? 2 : 1]);
    return AddSubstitute(argv[1], argv[2]);
}
