/*
 * PROJECT:     LiberNT Standalone Update Installer
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check a standalone update package and report why it is not installed
 * COPYRIGHT:   Copyright 2018 Denis Malikov (filedem@gmail.com)
 *              Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "wusa.h"

typedef struct _WUSA_OPTIONS
{
    PCWSTR Package;
    BOOL Quiet;
} WUSA_OPTIONS, *PWUSA_OPTIONS;

static VOID
ParseOptions(
    _In_ INT Count,
    _In_reads_(Count) PWSTR *Arguments,
    _Out_ PWUSA_OPTIONS Options)
{
    INT Index;

    ZeroMemory(Options, sizeof(*Options));
    for (Index = 1; Index < Count; Index++)
    {
        PCWSTR Argument = Arguments[Index];

        /* TODO: handle /uninstall, /extract, /log and the restart switches */
        if (_wcsicmp(Argument, L"/quiet") == 0)
            Options->Quiet = TRUE;
        else if (Argument[0] != L'/' && !Options->Package)
            Options->Package = Argument;
    }
}

static UINT
CALLBACK
FindScanCabinet(
    _In_ PVOID Context,
    _In_ UINT Notification,
    _In_ UINT_PTR Param1,
    _In_ UINT_PTR Param2)
{
    PFILE_IN_CABINET_INFO_W Info = (PFILE_IN_CABINET_INFO_W)Param1;

    if (Notification != SPFILENOTIFY_FILEINCABINET)
        return NO_ERROR;
    if (_wcsicmp(Info->NameInCabinet, L"WSUSSCAN.cab") == 0)
        *(PBOOL)Context = TRUE;
    return FILEOP_SKIP;
}

static DWORD
CheckPackage(
    _In_ PCWSTR Package)
{
    static const BYTE Cabinet[] = { 'M', 'S', 'C', 'F' };
    BYTE Signature[sizeof(Cabinet)];
    DWORD Error, Read = 0;
    BOOL HasScanCabinet = FALSE;
    HANDLE File;

    File = CreateFileW(Package, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return GetLastError();
    Error = ReadFile(File, Signature, sizeof(Signature), &Read, NULL) ? ERROR_SUCCESS : GetLastError();
    CloseHandle(File);
    if (Error != ERROR_SUCCESS)
        return Error;
    if (Read != sizeof(Signature) || memcmp(Signature, Cabinet, sizeof(Cabinet)) != 0)
        return ERROR_INVALID_DATA;

    /* The scan cabinet describes the update, and every package has one */
    if (!SetupIterateCabinetW(Package, 0, FindScanCabinet, &HasScanCabinet))
        return GetLastError();
    if (!HasScanCabinet)
        return ERROR_FILE_NOT_FOUND;

    /* TODO: install the packages of an update that applies to this system */
    return (DWORD)WU_E_NOT_APPLICABLE;
}

static VOID
ReportResult(
    _In_ HINSTANCE Instance,
    _In_ DWORD Result)
{
    WCHAR Title[64], Text[256];

    if (!LoadStringW(Instance, IDS_TITLE, Title, ARRAYSIZE(Title)))
        Title[0] = UNICODE_NULL;
    if (Result == (DWORD)WU_E_NOT_APPLICABLE)
    {
        if (!LoadStringW(Instance, IDS_NOT_APPLICABLE, Text, ARRAYSIZE(Text)))
            return;
    }
    else if (!FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, NULL, Result, 0, Text, ARRAYSIZE(Text), NULL))
    {
        return;
    }
    MessageBoxW(NULL, Text, Title, MB_OK | MB_ICONERROR);
}

int
WINAPI
wWinMain(
    _In_ HINSTANCE Instance,
    _In_opt_ HINSTANCE PrevInstance,
    _In_ PWSTR CommandLine,
    _In_ int ShowCommand)
{
    WUSA_OPTIONS Options;
    PWSTR *Arguments;
    DWORD Result;
    INT Count;

    Arguments = CommandLineToArgvW(GetCommandLineW(), &Count);
    if (!Arguments)
        return GetLastError();
    ParseOptions(Count, Arguments, &Options);
    Result = Options.Package ? CheckPackage(Options.Package) : ERROR_INVALID_PARAMETER;
    if (!Options.Quiet)
        ReportResult(Instance, Result);
    LocalFree(Arguments);
    return Result;
}
