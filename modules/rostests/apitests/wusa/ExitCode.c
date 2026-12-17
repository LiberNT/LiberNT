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

/* The scan cabinet inside is not one, so no system can install the package */
static const BYTE CabinetWithScanCabinet[] =
{
    0x4d, 0x53, 0x43, 0x46, 0x00, 0x00, 0x00, 0x00, 0x52, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x2c, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x03, 0x01, 0x01, 0x00, 0x01, 0x00, 0x00, 0x00, 0x4f, 0x53, 0x00, 0x00,
    0x49, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x8e, 0x5d, 0x7c, 0x0d, 0x20, 0x00,
    0x57, 0x53, 0x55, 0x53, 0x53, 0x43, 0x41, 0x4e, 0x2e, 0x63, 0x61, 0x62,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x00, 0x01, 0x00, 0x78
};

static BOOL
RunWusa(PCWSTR Package, PCWSTR Switches, PDWORD Result)
{
    STARTUPINFOW Startup = { sizeof(Startup) };
    WCHAR System[MAX_PATH], Command[2 * MAX_PATH + 64];
    PROCESS_INFORMATION Process;
    DWORD Length, Wait;
    BOOL Ret;

    Length = GetSystemDirectoryW(System, ARRAYSIZE(System));
    ok(Length != 0 && Length < ARRAYSIZE(System), "No system directory, error %lu\n", GetLastError());
    if (Length == 0 || Length >= ARRAYSIZE(System))
        return FALSE;
    if (Package)
        _snwprintf(Command, ARRAYSIZE(Command), L"\"%ls\\wusa.exe\" \"%ls\" %ls", System, Package, Switches);
    else
        _snwprintf(Command, ARRAYSIZE(Command), L"\"%ls\\wusa.exe\" %ls", System, Switches);
    Command[ARRAYSIZE(Command) - 1] = 0;

    Ret = CreateProcessW(NULL, Command, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Process);
    ok(Ret, "Could not start wusa, error %lu\n", GetLastError());
    if (!Ret)
        return FALSE;
    Wait = WaitForSingleObject(Process.hProcess, 30000);
    ok(Wait == WAIT_OBJECT_0, "wusa did not end, wait %lu\n", Wait);
    if (Wait != WAIT_OBJECT_0)
    {
        TerminateProcess(Process.hProcess, ERROR_TIMEOUT);
        WaitForSingleObject(Process.hProcess, 5000);
    }
    Ret = GetExitCodeProcess(Process.hProcess, Result);
    ok(Ret, "No exit code, error %lu\n", GetLastError());
    CloseHandle(Process.hThread);
    CloseHandle(Process.hProcess);
    return Ret && Wait == WAIT_OBJECT_0;
}

static BOOL
WritePackage(PCWSTR Path, const VOID *Data, DWORD Size)
{
    DWORD Written = 0;
    HANDLE File;
    BOOL Ret;

    File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
    ok(File != INVALID_HANDLE_VALUE, "Could not create %ls, error %lu\n", Path, GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    Ret = WriteFile(File, Data, Size, &Written, NULL) && Written == Size;
    ok(Ret, "Could not write %ls, error %lu\n", Path, GetLastError());
    CloseHandle(File);
    if (!Ret)
        DeleteFileW(Path);
    return Ret;
}

static BOOL
CreateTestDirectory(PWSTR Directory, DWORD Size)
{
    WCHAR Temp[MAX_PATH];
    DWORD Length;
    INT Written;
    BOOL Ret;

    Length = GetTempPathW(ARRAYSIZE(Temp), Temp);
    ok(Length != 0 && Length < ARRAYSIZE(Temp), "No temporary path, error %lu\n", GetLastError());
    if (Length == 0 || Length >= ARRAYSIZE(Temp))
        return FALSE;
    Written = _snwprintf(Directory, Size, L"%lswusa_%08lx_%08lx", Temp, GetCurrentProcessId(), GetTickCount());
    ok(Written > 0 && (DWORD)Written < Size, "The path of the test directory is too long\n");
    if (Written <= 0 || (DWORD)Written >= Size)
        return FALSE;
    Ret = CreateDirectoryW(Directory, NULL);
    ok(Ret, "Could not create %ls, error %lu\n", Directory, GetLastError());
    return Ret;
}

START_TEST(ExitCode)
{
    static const CHAR Text[] = "not an update";
    WCHAR Directory[MAX_PATH], Missing[MAX_PATH + 16], TextFile[MAX_PATH + 16], Cabinet[MAX_PATH + 16], Update[MAX_PATH + 16];
    DWORD Result, Unapplied;

    if (!CreateTestDirectory(Directory, ARRAYSIZE(Directory)))
        return;
    swprintf(Missing, ARRAYSIZE(Missing), L"%ls\\missing.msu", Directory);
    swprintf(TextFile, ARRAYSIZE(TextFile), L"%ls\\text.msu", Directory);
    swprintf(Cabinet, ARRAYSIZE(Cabinet), L"%ls\\cabinet.msu", Directory);
    swprintf(Update, ARRAYSIZE(Update), L"%ls\\update.msu", Directory);

    if (RunWusa(Missing, L"/quiet /norestart", &Result))
        ok(Result == ERROR_FILE_NOT_FOUND, "A missing package returned 0x%lx\n", Result);

    if (RunWusa(NULL, L"/quiet /norestart", &Result))
        ok(Result == ERROR_INVALID_PARAMETER, "No package returned 0x%lx\n", Result);

    if (WritePackage(TextFile, Text, sizeof(Text) - 1))
    {
        if (RunWusa(TextFile, L"/quiet /norestart", &Result))
        {
            ok(Result == ERROR_INVALID_DATA || broken(!is_reactos() && Result == ERROR_INVALID_PARAMETER) /* before 24H2 */,
               "A text file returned 0x%lx\n", Result);
        }
        ok(DeleteFileW(TextFile), "Could not delete %ls, error %lu\n", TextFile, GetLastError());
    }

    if (WritePackage(Cabinet, CabinetWithoutUpdate, sizeof(CabinetWithoutUpdate)))
    {
        if (RunWusa(Cabinet, L"/quiet /norestart", &Unapplied))
        {
            ok(Unapplied == ERROR_FILE_NOT_FOUND || broken(!is_reactos() && Unapplied == (DWORD)REGDB_E_CLASSNOTREG) /* no update service */,
               "A cabinet without an update returned 0x%lx\n", Unapplied);
            if (RunWusa(Cabinet, L"/bogus /quiet", &Result))
                ok(Result == Unapplied, "An unknown switch changed the result from 0x%lx to 0x%lx\n", Unapplied, Result);
        }
        ok(DeleteFileW(Cabinet), "Could not delete %ls, error %lu\n", Cabinet, GetLastError());
    }

    if (WritePackage(Update, CabinetWithScanCabinet, sizeof(CabinetWithScanCabinet)))
    {
        if (RunWusa(Update, L"/quiet /norestart", &Result))
        {
            trace("A package with a scan cabinet returned 0x%lx\n", Result);
            ok(Result != ERROR_SUCCESS, "A package that was not installed returned success\n");
        }
        ok(DeleteFileW(Update), "Could not delete %ls, error %lu\n", Update, GetLastError());
    }

    ok(RemoveDirectoryW(Directory), "Could not remove %ls, error %lu\n", Directory, GetLastError());
}
