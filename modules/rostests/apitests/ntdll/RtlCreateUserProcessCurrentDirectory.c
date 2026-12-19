/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A native process whose current directory cannot be opened keeps the path and holds no directory
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include "cwdchild/cwdchild.h"

START_TEST(RtlCreateUserProcessCurrentDirectory)
{
    WCHAR Child[MAX_PATH];
    UNICODE_STRING ImagePath, CommandLine;
    UNICODE_STRING CurrentDirectory = RTL_CONSTANT_STRING(L"\\SystemRoot\\System32");
    PRTL_USER_PROCESS_PARAMETERS Parameters = NULL;
    RTL_USER_PROCESS_INFORMATION Info;
    PROCESS_BASIC_INFORMATION Basic;
    PWSTR Slash;
    NTSTATUS Status;

    ok(GetModuleFileNameW(NULL, Child, RTL_NUMBER_OF(Child)) != 0, "GetModuleFileNameW failed: %lu\n", GetLastError());
    Slash = wcsrchr(Child, L'\\');
    ok(Slash != NULL, "no directory in %S\n", Child);
    if (Slash == NULL)
        return;
    StringCchCopyW(Slash + 1, RTL_NUMBER_OF(Child) - (Slash + 1 - Child), L"cwdchild.exe");
    if (GetFileAttributesW(Child) == INVALID_FILE_ATTRIBUTES)
    {
        skip("%S is missing\n", Child);
        return;
    }

    ok(RtlDosPathNameToNtPathName_U(Child, &ImagePath, NULL, NULL), "no NT path for %S\n", Child);
    RtlInitUnicodeString(&CommandLine, Child);
    Status = RtlCreateProcessParametersEx(&Parameters, &ImagePath, NULL, &CurrentDirectory, &CommandLine, NULL,
                                          NULL, NULL, NULL, NULL, RTL_USER_PROCESS_PARAMETERS_NORMALIZED);
    ok_ntstatus(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
    {
        Status = RtlCreateUserProcess(&ImagePath, OBJ_CASE_INSENSITIVE, Parameters, NULL, NULL, NULL, FALSE, NULL, NULL,
                                      &Info);
        ok_ntstatus(Status, STATUS_SUCCESS);
        RtlDestroyProcessParameters(Parameters);
    }
    RtlFreeUnicodeString(&ImagePath);
    if (!NT_SUCCESS(Status))
        return;

    Status = NtResumeThread(Info.ThreadHandle, NULL);
    ok_ntstatus(Status, STATUS_SUCCESS);
    Status = NtWaitForSingleObject(Info.ProcessHandle, FALSE, NULL);
    ok_ntstatus(Status, STATUS_WAIT_0);
    Status = NtQueryInformationProcess(Info.ProcessHandle, ProcessBasicInformation, &Basic, sizeof(Basic), NULL);
    ok_ntstatus(Status, STATUS_SUCCESS);
    ok(Basic.ExitStatus == CWDCHILD_PATH_ONLY,
       "child exit 0x%lx: 0x%x = a directory was opened for it, 0x%x = its path was replaced\n",
       Basic.ExitStatus, CWDCHILD_HANDLE_OPEN, CWDCHILD_NO_PATH);

    NtClose(Info.ThreadHandle);
    NtClose(Info.ProcessHandle);
}
