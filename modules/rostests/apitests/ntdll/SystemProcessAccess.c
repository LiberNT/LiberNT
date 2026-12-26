/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the rights the System process and its threads give to other processes
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define SYSTEM_PROCESS_ID ((HANDLE)4)
#define PROCESS_RIGHTS (SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION)
#define THREAD_RIGHTS (SYNCHRONIZE | THREAD_QUERY_LIMITED_INFORMATION)

typedef NTSTATUS (NTAPI *PFN_OPEN)(PHANDLE, ACCESS_MASK, POBJECT_ATTRIBUTES, PCLIENT_ID);

static const ACCESS_MASK WideRights[] =
{
    PROCESS_ALL_ACCESS,
    MAXIMUM_ALLOWED,
    GENERIC_READ,
    GENERIC_WRITE,
    GENERIC_EXECUTE,
    GENERIC_ALL
};

static
HANDLE
FindSystemThread(VOID)
{
    PSYSTEM_PROCESS_INFORMATION Information;
    ULONG Length = 0x10000;
    HANDLE Thread = NULL;
    PVOID Buffer = NULL;
    NTSTATUS Status;

    do
    {
        if (Buffer)
            RtlFreeHeap(RtlGetProcessHeap(), 0, Buffer);
        Length *= 2;
        Buffer = RtlAllocateHeap(RtlGetProcessHeap(), 0, Length);
        if (!Buffer)
            return NULL;
        Status = NtQuerySystemInformation(SystemProcessInformation, Buffer, Length, NULL);
    } while (Status == STATUS_INFO_LENGTH_MISMATCH);

    ok_ntstatus(Status, STATUS_SUCCESS);
    Information = Buffer;
    while (NT_SUCCESS(Status))
    {
        if (Information->UniqueProcessId == SYSTEM_PROCESS_ID && Information->NumberOfThreads != 0)
        {
            Thread = ((PSYSTEM_THREAD_INFORMATION)(Information + 1))->ClientId.UniqueThread;
            break;
        }
        if (Information->NextEntryOffset == 0)
            break;
        Information = (PSYSTEM_PROCESS_INFORMATION)((PUCHAR)Information + Information->NextEntryOffset);
    }
    RtlFreeHeap(RtlGetProcessHeap(), 0, Buffer);
    return Thread;
}

static
VOID
Test_Open(
    _In_ PCSTR Name,
    _In_ PFN_OPEN Open,
    _In_ PCLIENT_ID ClientId,
    _In_ ACCESS_MASK Access,
    _In_ NTSTATUS Expected)
{
    OBJECT_ATTRIBUTES ObjectAttributes;
    HANDLE Handle = NULL;
    NTSTATUS Status;

    InitializeObjectAttributes(&ObjectAttributes, NULL, 0, NULL, NULL);
    Status = Open(&Handle, Access, &ObjectAttributes, ClientId);
    ok(Status == Expected, "%s 0x%08lx: status is 0x%08lx, expected 0x%08lx\n", Name, Access, Status, Expected);
    if (NT_SUCCESS(Status))
        NtClose(Handle);
}

static
VOID
Test_Rights(
    _In_ PCSTR Name,
    _In_ PFN_OPEN Open,
    _In_ PCLIENT_ID ClientId,
    _In_ ACCESS_MASK Allowed)
{
    ACCESS_MASK Access;
    ULONG Index;

    for (Access = 1; Access <= SYNCHRONIZE; Access <<= 1)
        Test_Open(Name, Open, ClientId, Access, (Access & Allowed) ? STATUS_SUCCESS : STATUS_ACCESS_DENIED);
    Test_Open(Name, Open, ClientId, Allowed, STATUS_SUCCESS);
    for (Index = 0; Index < RTL_NUMBER_OF(WideRights); Index++)
        Test_Open(Name, Open, ClientId, WideRights[Index], STATUS_ACCESS_DENIED);
}

static
VOID
Test_Duplicate(
    _In_ PCSTR Name,
    _In_ PFN_OPEN Open,
    _In_ PCLIENT_ID ClientId,
    _In_ ACCESS_MASK Allowed)
{
    OBJECT_ATTRIBUTES ObjectAttributes;
    HANDLE Handle, Copy;
    ACCESS_MASK Access;
    NTSTATUS Status, Expected;

    InitializeObjectAttributes(&ObjectAttributes, NULL, 0, NULL, NULL);
    Status = Open(&Handle, Allowed, &ObjectAttributes, ClientId);
    ok(Status == STATUS_SUCCESS, "%s: status is 0x%08lx\n", Name, Status);
    if (!NT_SUCCESS(Status))
        return;

    for (Access = 1; Access <= SYNCHRONIZE; Access <<= 1)
    {
        Expected = (Access & Allowed) ? STATUS_SUCCESS : STATUS_ACCESS_DENIED;
        Copy = NULL;
        Status = NtDuplicateObject(NtCurrentProcess(), Handle, NtCurrentProcess(), &Copy, Access, 0, 0);
        ok(Status == Expected, "%s copy 0x%08lx: status is 0x%08lx, expected 0x%08lx\n",
           Name, Access, Status, Expected);
        if (NT_SUCCESS(Status))
            NtClose(Copy);
    }
    Copy = NULL;
    Status = NtDuplicateObject(NtCurrentProcess(), Handle, NtCurrentProcess(), &Copy, 0, 0, DUPLICATE_SAME_ACCESS);
    ok(Status == STATUS_SUCCESS, "%s same access: status is 0x%08lx\n", Name, Status);
    if (NT_SUCCESS(Status))
        NtClose(Copy);
    NtClose(Handle);
}

START_TEST(SystemProcessAccess)
{
    CLIENT_ID Process = { SYSTEM_PROCESS_ID, NULL };
    CLIENT_ID Thread = { NULL, NULL };
    BOOLEAN Enabled, Ignored;
    NTSTATUS Status;
    ULONG Pass;

    Thread.UniqueThread = FindSystemThread();
    ok(Thread.UniqueThread != NULL, "The System process has no thread\n");
    Status = RtlAdjustPrivilege(SE_DEBUG_PRIVILEGE, FALSE, FALSE, &Enabled);
    if (!NT_SUCCESS(Status))
    {
        skip("The debug privilege is not held (0x%08lx)\n", Status);
        return;
    }
    for (Pass = 0; Pass < 2; Pass++)
    {
        winetest_push_context("debug privilege %lu", Pass);
        Status = RtlAdjustPrivilege(SE_DEBUG_PRIVILEGE, (BOOLEAN)Pass, FALSE, &Ignored);
        ok_ntstatus(Status, STATUS_SUCCESS);
        Test_Rights("process", NtOpenProcess, &Process, PROCESS_RIGHTS);
        Test_Rights("thread", NtOpenThread, &Thread, THREAD_RIGHTS);
        Test_Duplicate("process", NtOpenProcess, &Process, PROCESS_RIGHTS);
        Test_Duplicate("thread", NtOpenThread, &Thread, THREAD_RIGHTS);
        winetest_pop_context();
    }
    RtlAdjustPrivilege(SE_DEBUG_PRIVILEGE, Enabled, FALSE, &Ignored);
}
