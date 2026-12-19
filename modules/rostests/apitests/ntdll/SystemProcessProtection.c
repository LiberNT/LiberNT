/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the protection level of the processes that run the system
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

#define PROTECTION_WINTCB_LIGHT 0x61

static
VOID
Test_ProcessProtection(
    _In_ PSYSTEM_PROCESS_INFORMATION Information,
    _In_ PCWSTR Name)
{
    UNICODE_STRING ImageName;
    ULONG Count = 0;

    RtlInitUnicodeString(&ImageName, Name);
    for (;;)
    {
        if (RtlEqualUnicodeString(&Information->ImageName, &ImageName, TRUE))
        {
            OBJECT_ATTRIBUTES ObjectAttributes;
            CLIENT_ID ClientId = { Information->UniqueProcessId, NULL };
            UCHAR Level = 0xFF;
            HANDLE Process;
            NTSTATUS Status;

            Count++;
            InitializeObjectAttributes(&ObjectAttributes, NULL, 0, NULL, NULL);
            Status = NtOpenProcess(&Process, PROCESS_QUERY_LIMITED_INFORMATION, &ObjectAttributes, &ClientId);
            ok(Status == STATUS_SUCCESS, "%ls: NtOpenProcess returned 0x%08lx\n", Name, Status);
            if (NT_SUCCESS(Status))
            {
                Status = NtQueryInformationProcess(Process, ProcessProtectionInformation, &Level, sizeof(Level), NULL);
                ok(Status == STATUS_SUCCESS, "%ls: query returned 0x%08lx\n", Name, Status);
                ok(Level == PROTECTION_WINTCB_LIGHT, "%ls: level is 0x%02x\n", Name, Level);
                NtClose(Process);
            }
        }

        if (Information->NextEntryOffset == 0)
            break;
        Information = (PSYSTEM_PROCESS_INFORMATION)((PUCHAR)Information + Information->NextEntryOffset);
    }
    ok(Count != 0, "%ls is not running\n", Name);
}

START_TEST(SystemProcessProtection)
{
    PVOID Buffer = NULL;
    ULONG Length = 0x10000;
    BOOLEAN Enabled;
    NTSTATUS Status;

    Status = RtlAdjustPrivilege(SE_DEBUG_PRIVILEGE, TRUE, FALSE, &Enabled);
    if (!NT_SUCCESS(Status))
    {
        skip("The debug privilege is not held (0x%08lx)\n", Status);
        return;
    }

    do
    {
        if (Buffer)
            RtlFreeHeap(RtlGetProcessHeap(), 0, Buffer);
        Length *= 2;
        Buffer = RtlAllocateHeap(RtlGetProcessHeap(), 0, Length);
        if (!Buffer)
        {
            skip("Out of memory\n");
            return;
        }
        Status = NtQuerySystemInformation(SystemProcessInformation, Buffer, Length, NULL);
    } while (Status == STATUS_INFO_LENGTH_MISMATCH);

    ok_ntstatus(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
    {
        Test_ProcessProtection(Buffer, L"smss.exe");
        Test_ProcessProtection(Buffer, L"csrss.exe");
        Test_ProcessProtection(Buffer, L"wininit.exe");
        Test_ProcessProtection(Buffer, L"services.exe");
    }
    RtlFreeHeap(RtlGetProcessHeap(), 0, Buffer);
}
