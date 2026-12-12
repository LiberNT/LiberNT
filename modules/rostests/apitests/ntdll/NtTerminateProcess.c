/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test ending a process that never had a thread
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

static
ULONG
HandleCountOf(
    _In_ HANDLE Handle)
{
    OBJECT_BASIC_INFORMATION Info;
    NTSTATUS Status;

    Status = NtQueryObject(Handle, ObjectBasicInformation, &Info, sizeof(Info), NULL);
    ok_ntstatus(Status, STATUS_SUCCESS);
    return NT_SUCCESS(Status) ? Info.HandleCount : 0;
}

static
HANDLE
OpenOwnImageSection(VOID)
{
    WCHAR Path[MAX_PATH];
    HANDLE File;
    HANDLE Section = NULL;
    NTSTATUS Status;

    GetModuleFileNameW(NULL, Path, ARRAYSIZE(Path));
    File = CreateFileW(Path, GENERIC_READ | GENERIC_EXECUTE, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "CreateFileW failed with %lu\n", GetLastError());
    if (File == INVALID_HANDLE_VALUE) return NULL;

    Status = NtCreateSection(&Section, SECTION_ALL_ACCESS, NULL, NULL, PAGE_EXECUTE, SEC_IMAGE, File);
    ok_ntstatus(Status, STATUS_SUCCESS);
    CloseHandle(File);
    return NT_SUCCESS(Status) ? Section : NULL;
}

static
VOID
Test_ThreadlessProcessClosesInheritedHandles(VOID)
{
    SECURITY_ATTRIBUTES Attributes = { sizeof(Attributes), NULL, TRUE };
    PROCESS_BASIC_INFORMATION Basic;
    HANDLE Read;
    HANDLE Write;
    HANDLE Section;
    HANDLE Process = NULL;
    DWORD Available;
    NTSTATUS Status;
    BOOL Peeked;

    if (!CreatePipe(&Read, &Write, &Attributes, 0))
    {
        skip("CreatePipe failed with %lu\n", GetLastError());
        return;
    }
    ok(SetHandleInformation(Read, HANDLE_FLAG_INHERIT, 0), "SetHandleInformation failed with %lu\n", GetLastError());

    Section = OpenOwnImageSection();
    if (Section == NULL)
    {
        CloseHandle(Read);
        CloseHandle(Write);
        return;
    }

    Status = NtCreateProcessEx(&Process, PROCESS_ALL_ACCESS, NULL, NtCurrentProcess(),
                               PROCESS_CREATE_FLAGS_INHERIT_HANDLES, Section, NULL, NULL, 0);
    ok_ntstatus(Status, STATUS_SUCCESS);
    NtClose(Section);
    if (!NT_SUCCESS(Status))
    {
        CloseHandle(Read);
        CloseHandle(Write);
        return;
    }

    ok_long(HandleCountOf(Write), 2);

    Status = NtTerminateProcess(Process, STATUS_UNSUCCESSFUL);
    ok_ntstatus(Status, STATUS_NOTHING_TO_TERMINATE);
    ok_long(WaitForSingleObject(Process, 0), WAIT_OBJECT_0);

    Status = NtQueryInformationProcess(Process, ProcessBasicInformation, &Basic, sizeof(Basic), NULL);
    ok_ntstatus(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status)) ok_ntstatus(Basic.ExitStatus, STATUS_PENDING);

    ok_long(HandleCountOf(Write), 1);

    NtClose(Process);
    ok_long(HandleCountOf(Write), 1);

    CloseHandle(Write);
    SetLastError(0xdeadbeef);
    Available = 0xdeadbeef;
    Peeked = PeekNamedPipe(Read, NULL, 0, NULL, &Available, NULL);
    ok(!Peeked, "PeekNamedPipe succeeded with %lu bytes available\n", Available);
    ok_long(GetLastError(), ERROR_BROKEN_PIPE);

    CloseHandle(Read);
}

START_TEST(NtTerminateProcess)
{
    Test_ThreadlessProcessClosesInheritedHandles();
}
