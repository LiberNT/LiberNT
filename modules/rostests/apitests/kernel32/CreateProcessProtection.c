/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the protection level attribute of CreateProcess
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"
#include <ndk/psfuncs.h>

static
VOID
Test_Level(
    _In_ DWORD Level,
    _In_ DWORD CreationFlags,
    _In_ DWORD ExpectedError)
{
    UCHAR Buffer[256];
    LPPROC_THREAD_ATTRIBUTE_LIST List = (LPPROC_THREAD_ATTRIBUTE_LIST)Buffer;
    STARTUPINFOEXW StartupInfo = { { sizeof(StartupInfo) } };
    PROCESS_INFORMATION ProcessInformation;
    SIZE_T Size = sizeof(Buffer);
    WCHAR Path[MAX_PATH];
    UCHAR Protection = 0xFF;
    NTSTATUS Status;
    BOOL Success;

    Success = InitializeProcThreadAttributeList(List, 1, 0, &Size);
    ok(Success, "InitializeProcThreadAttributeList failed with %lu\n", GetLastError());
    if (!Success)
        return;
    Success = UpdateProcThreadAttribute(List, 0, PROC_THREAD_ATTRIBUTE_PROTECTION_LEVEL, &Level, sizeof(Level), NULL, NULL);
    ok(Success, "UpdateProcThreadAttribute failed with %lu\n", GetLastError());
    StartupInfo.lpAttributeList = List;

    GetModuleFileNameW(NULL, Path, ARRAYSIZE(Path));
    SetLastError(0xdeadbeef);
    Success = CreateProcessW(Path, NULL, NULL, NULL, FALSE,
                             CREATE_SUSPENDED | EXTENDED_STARTUPINFO_PRESENT | CreationFlags,
                             NULL, NULL, &StartupInfo.StartupInfo, &ProcessInformation);
    ok(Success == (ExpectedError == ERROR_SUCCESS), "Level 0x%lx, flags 0x%lx: returned %d\n", Level, CreationFlags, Success);
    if (Success)
    {
        Status = NtQueryInformationProcess(ProcessInformation.hProcess, ProcessProtectionInformation,
                                           &Protection, sizeof(Protection), NULL);
        ok(Status == STATUS_SUCCESS, "NtQueryInformationProcess returned 0x%08lx\n", Status);
        ok(Protection == 0, "Level 0x%lx, flags 0x%lx: protection is 0x%02x\n", Level, CreationFlags, Protection);
        TerminateProcess(ProcessInformation.hProcess, 0);
        CloseHandle(ProcessInformation.hThread);
        CloseHandle(ProcessInformation.hProcess);
    }
    else
    {
        ok(GetLastError() == ExpectedError, "Level 0x%lx, flags 0x%lx: error is %lu\n", Level, CreationFlags, GetLastError());
    }
    DeleteProcThreadAttributeList(List);
}

START_TEST(CreateProcessProtection)
{
    Test_Level(PROTECTION_LEVEL_WINTCB_LIGHT, 0, ERROR_INVALID_PARAMETER);
    Test_Level(PROTECTION_LEVEL_PPL_APP + 1, CREATE_PROTECTED_PROCESS, ERROR_INVALID_PARAMETER);
    Test_Level(PROTECTION_LEVEL_SAME, CREATE_PROTECTED_PROCESS, ERROR_SUCCESS);
}
