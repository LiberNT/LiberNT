/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check the names NDIS builds for lightweight and intermediate adapters
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/network/ndis/ndis/60adapter.c"
#include <hostrt.h>

#define GUARD 64

static PUCHAR Block;
static SIZE_T BlockSize;
static ULONG PathChars;

/* Every block carries a guard; the last one stays readable after it is freed */
PVOID NTAPI ExAllocatePoolWithTag(POOL_TYPE PoolType, SIZE_T NumberOfBytes, ULONG Tag)
{
    (void)PoolType; (void)Tag;
    Block = malloc(NumberOfBytes + GUARD);
    RtlFillMemory(Block + NumberOfBytes, GUARD, 0xA5);
    BlockSize = NumberOfBytes;
    return Block;
}

VOID NTAPI ExFreePoolWithTag(PVOID P, ULONG Tag)
{
    (void)Tag;
    if (P != Block)
        free(P);
}

static BOOLEAN GuardIntact(VOID)
{
    SIZE_T i;

    for (i = 0; i < GUARD; i++)
    {
        if (Block[BlockSize + i] != 0xA5)
            return FALSE;
    }
    return TRUE;
}

NTSTATUS NTAPI ZwOpenKey(PHANDLE KeyHandle, ACCESS_MASK DesiredAccess, POBJECT_ATTRIBUTES ObjectAttributes)
{
    (void)DesiredAccess; (void)ObjectAttributes;
    *KeyHandle = (HANDLE)1;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwClose(HANDLE Handle) { (void)Handle; return STATUS_SUCCESS; }

/* The interface's IfType, and the serialized NetSetup property: eight ULONGs, hive 0, then the path */
NTSTATUS NTAPI ZwQueryValueKey(HANDLE KeyHandle, PUNICODE_STRING ValueName, KEY_VALUE_INFORMATION_CLASS KeyValueInformationClass,
                               PVOID KeyValueInformation, ULONG Length, PULONG ResultLength)
{
    BOOLEAN IfType = ValueName->Length != 0;
    ULONG DataLength = IfType ? sizeof(ULONG) : 8 * sizeof(ULONG) + (PathChars + 1) * sizeof(WCHAR);
    ULONG Needed = FIELD_OFFSET(KEY_VALUE_PARTIAL_INFORMATION, Data) + DataLength;
    PKEY_VALUE_PARTIAL_INFORMATION Info = KeyValueInformation;
    ULONG i;

    (void)KeyHandle;
    HOST_CHECK(KeyValueInformationClass == KeyValuePartialInformation);
    *ResultLength = Needed;
    if (Info == NULL || Length < Needed)
        return STATUS_BUFFER_TOO_SMALL;
    RtlZeroMemory(Info, Needed);
    Info->DataLength = DataLength;
    if (IfType)
    {
        Info->Type = REG_DWORD;
        *(PULONG)Info->Data = 6;
    }
    else
    {
        PWCHAR Path = (PWCHAR)&Info->Data[8 * sizeof(ULONG)];

        Info->Type = REG_BINARY;
        for (i = 0; i < PathChars; i++)
            Path[i] = (WCHAR)('a' + i % 26);
    }
    return STATUS_SUCCESS;
}

int main(void)
{
    GUID Guid = { 0 };
    NET_IFTYPE Type = 0;
    UNICODE_STRING Path;
    NTSTATUS Status;

    PathChars = 32760;
    Block = NULL;
    Status = Ndis6ReadLwmInterface(&Guid, &Type, &Path);
    HOST_CHECK_MSG(!NT_SUCCESS(Status), "a configuration path longer than a counted string can hold was accepted");
    HOST_CHECK_MSG(!Block || GuardIntact(), "the configuration path was copied past the end of its block");

    PathChars = 20;
    Block = NULL;
    Status = Ndis6ReadLwmInterface(&Guid, &Type, &Path);
    HOST_CHECK_MSG(NT_SUCCESS(Status) && Type == 6 && Block && GuardIntact() && Path.Length == (43 + 20) * sizeof(WCHAR) &&
                   Path.Buffer[43] == 'a' && Path.Buffer[Path.Length / 2] == 0,
                   "a configuration path of normal length was not built after the hive prefix");
    return HOST_CHECK_DONE();
}
