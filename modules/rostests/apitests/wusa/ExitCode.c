/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Exit codes of the standalone update installer when it installs nothing
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <windef.h>
#include <winbase.h>
#include <stdio.h>

static const BYTE CabinetWithoutUpdate[] =
{
    0x4d, 0x53, 0x43, 0x46, 0x00, 0x00, 0x00, 0x00, 0x4b, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x2c, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x03, 0x01, 0x01, 0x00, 0x01, 0x00, 0x00, 0x00, 0x4f, 0x53, 0x00, 0x00,
    0x42, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x8e, 0x5d, 0x7c, 0x0d, 0x20, 0x00,
    0x61, 0x2e, 0x74, 0x78, 0x74, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x00,
    0x01, 0x00, 0x78
};

static DWORD
RunWusa(PCWSTR Package, PCWSTR Switches)
{
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    WCHAR Command[MAX_PATH + 64];
    DWORD Result = 0;

    if (Package)
        _snwprintf(Command, ARRAYSIZE(Command), L"wusa.exe \"%ls\" %ls", Package, Switches);
    else
        _snwprintf(Command, ARRAYSIZE(Command), L"wusa.exe %ls", Switches);
    Command[ARRAYSIZE(Command) - 1] = 0;
    if (!CreateProcessW(NULL, Command, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Process))
    {
        ok(FALSE, "Could not start wusa, error %lu\n", GetLastError());
        return 0;
    }
    WaitForSingleObject(Process.hProcess, INFINITE);
    GetExitCodeProcess(Process.hProcess, &Result);
    CloseHandle(Process.hThread);
    CloseHandle(Process.hProcess);
    return Result;
}

static BOOL
WritePackage(PCWSTR Path, const VOID *Data, DWORD Size)
{
    HANDLE File;
    DWORD Written = 0;
    BOOL Success;

    File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    Success = WriteFile(File, Data, Size, &Written, NULL) && Written == Size;
    CloseHandle(File);
    return Success;
}

START_TEST(ExitCode)
{
    static const CHAR Text[] = "not an update";
    WCHAR Temp[MAX_PATH], Package[MAX_PATH];
    DWORD Result, Unapplied;

    if (!GetTempPathW(ARRAYSIZE(Temp), Temp) || !GetTempFileNameW(Temp, L"msu", 0, Package))
    {
        ok(FALSE, "No temporary file, error %lu\n", GetLastError());
        return;
    }
    ok(DeleteFileW(Package), "Could not delete the package, error %lu\n", GetLastError());

    Result = RunWusa(Package, L"/quiet /norestart");
    ok(Result == ERROR_FILE_NOT_FOUND, "A missing package returned 0x%lx\n", Result);

    Result = RunWusa(NULL, L"/quiet /norestart");
    ok(Result == ERROR_INVALID_PARAMETER, "No package returned 0x%lx\n", Result);

    if (WritePackage(Package, Text, sizeof(Text) - 1))
    {
        Result = RunWusa(Package, L"/quiet /norestart");
        ok(Result == ERROR_INVALID_DATA || broken(!is_reactos() && Result == ERROR_INVALID_PARAMETER) /* before 24H2 */,
           "A text file returned 0x%lx\n", Result);
    }
    else
    {
        ok(FALSE, "Could not write the text file, error %lu\n", GetLastError());
    }

    if (WritePackage(Package, CabinetWithoutUpdate, sizeof(CabinetWithoutUpdate)))
    {
        Unapplied = RunWusa(Package, L"/quiet /norestart");
        ok(Unapplied == ERROR_FILE_NOT_FOUND || broken(!is_reactos() && Unapplied == (DWORD)REGDB_E_CLASSNOTREG) /* no update service */,
           "A cabinet without an update returned 0x%lx\n", Unapplied);

        Result = RunWusa(Package, L"/bogus /quiet");
        ok(Result == Unapplied, "An unknown switch changed the result from 0x%lx to 0x%lx\n", Unapplied, Result);
    }
    else
    {
        ok(FALSE, "Could not write the cabinet, error %lu\n", GetLastError());
    }

    DeleteFileW(Package);
}
