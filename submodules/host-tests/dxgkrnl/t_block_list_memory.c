/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A block list that cannot be read for lack of memory is reported, not taken as read and empty
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/directx/dxgkrnl/blocklist.c"
#include <hostrt.h>
#include <stdlib.h>

static const WCHAR Rule[] = L"Vendor=*#Device=*#Version=*#Model=*#";
static const WCHAR Data[] = L"Driver\0";
static int OpenKeys, FailAllocation;

PVOID NTAPI ExAllocatePoolWithTag(POOL_TYPE PoolType, SIZE_T NumberOfBytes, ULONG Tag)
{
    return FailAllocation ? NULL : malloc(NumberOfBytes);
}

VOID NTAPI ExFreePoolWithTag(PVOID P, ULONG Tag)
{
    free(P);
}

NTSTATUS NTAPI ZwOpenKey(PHANDLE KeyHandle, ACCESS_MASK DesiredAccess, POBJECT_ATTRIBUTES ObjectAttributes)
{
    OpenKeys++;
    *KeyHandle = (HANDLE)1;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwClose(HANDLE Handle)
{
    OpenKeys--;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwQueryKey(HANDLE KeyHandle, KEY_INFORMATION_CLASS KeyInformationClass, PVOID KeyInformation,
                          ULONG Length, PULONG ResultLength)
{
    PKEY_FULL_INFORMATION Info = KeyInformation;

    RtlZeroMemory(Info, sizeof(*Info));
    Info->Values = 1;
    Info->MaxValueNameLen = sizeof(Rule) - sizeof(WCHAR);
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwEnumerateValueKey(HANDLE KeyHandle, ULONG Index, KEY_VALUE_INFORMATION_CLASS KeyValueInformationClass,
                                   PVOID KeyValueInformation, ULONG Length, PULONG ResultLength)
{
    PKEY_VALUE_BASIC_INFORMATION Info = KeyValueInformation;

    Info->Type = REG_MULTI_SZ;
    Info->NameLength = sizeof(Rule) - sizeof(WCHAR);
    memcpy(Info->Name, Rule, Info->NameLength);
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwQueryValueKey(HANDLE KeyHandle, PUNICODE_STRING ValueName,
                               KEY_VALUE_INFORMATION_CLASS KeyValueInformationClass, PVOID KeyValueInformation,
                               ULONG Length, PULONG ResultLength)
{
    PKEY_VALUE_PARTIAL_INFORMATION Info = KeyValueInformation;
    ULONG Needed = FIELD_OFFSET(KEY_VALUE_PARTIAL_INFORMATION, Data) + sizeof(Data);

    *ResultLength = Needed;
    if (Length < Needed)
        return STATUS_BUFFER_TOO_SMALL;
    Info->Type = REG_MULTI_SZ;
    Info->DataLength = sizeof(Data);
    memcpy(Info->Data, Data, sizeof(Data));
    return STATUS_SUCCESS;
}

int main(void)
{
    DXGKP_BLOCKLIST_TARGET Target;
    DXGKP_BLOCKLIST_MATCHES Matches;
    NTSTATUS Status;

    RtlZeroMemory(&Target, sizeof(Target));
    RtlZeroMemory(&Matches, sizeof(Matches));
    Status = DxgkpBlockListFindStrings(L"K", &Target, &Matches);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS && Matches.Count == 1 && OpenKeys == 0,
                   "a matching block list rule was not read: 0x%08x, %u matches", Status, Matches.Count);
    RtlZeroMemory(&Matches, sizeof(Matches));
    FailAllocation = 1;
    Status = DxgkpBlockListFindStrings(L"K", &Target, &Matches);
    HOST_CHECK_MSG(Status == STATUS_INSUFFICIENT_RESOURCES && Matches.Count == 0 && OpenKeys == 0,
                   "a block list that could not be read for lack of memory was reported as 0x%08x", Status);
    return HOST_CHECK_DONE();
}
