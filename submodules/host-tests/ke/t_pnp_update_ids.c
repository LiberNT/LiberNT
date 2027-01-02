/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     New IDs of a device are stored only once the choice of its driver is requested
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/io/pnpmgr/pnpstate.c"
#include <hostrt.h>

static WCHAR OldIds[] = L"OLD\0", NewIds[] = L"NEW\0";
static WCHAR StoredIds[8];
static ULONG StoredLength;
static NTSTATUS ReadStatus;
static BOOLEAN RequestWorks, RequestMade;
static int Instance;

NTSTATUS NTAPI IopGetRegistryValue(HANDLE Key, PWSTR Name, PKEY_VALUE_FULL_INFORMATION *Result)
{
    PKEY_VALUE_FULL_INFORMATION Value;

    HOST_CHECK(Key == &Instance && !_wcsicmp(Name, L"HardwareID"));
    if (!NT_SUCCESS(ReadStatus))
        return ReadStatus;
    Value = ExAllocatePoolWithTag(PagedPool, sizeof(*Value) + StoredLength, TAG_IO);
    Value->Type = REG_MULTI_SZ;
    Value->DataOffset = sizeof(*Value);
    Value->DataLength = StoredLength;
    RtlCopyMemory(Value + 1, StoredIds, StoredLength);
    *Result = Value;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwSetValueKey(HANDLE Key, PUNICODE_STRING Name, ULONG Index, ULONG Type, PVOID Data, ULONG Size)
{
    HOST_CHECK(Key == &Instance && !_wcsicmp(Name->Buffer, L"HardwareID"));
    HOST_CHECK(Index == 0 && Type == REG_MULTI_SZ && Size <= sizeof(StoredIds));
    RtlCopyMemory(StoredIds, Data, Size);
    StoredLength = Size;
    return STATUS_SUCCESS;
}

BOOLEAN IopRequestDriverChoice(_In_ HANDLE InstanceKey, _Inout_ PBOOLEAN Requested)
{
    HOST_CHECK(InstanceKey == &Instance);
    HOST_CHECK_MSG(StoredIds[0] == L'O', "the new IDs are stored before the request");
    RequestMade = RequestWorks;
    *Requested |= RequestWorks;
    return RequestWorks;
}

static void Check(PCSTR Name, PWSTR Ids, NTSTATUS Status, BOOLEAN Works, BOOLEAN Changed, WCHAR Stored)
{
    BOOLEAN Requested = FALSE, Result;

    RtlCopyMemory(StoredIds, OldIds, sizeof(OldIds));
    StoredLength = sizeof(OldIds);
    ReadStatus = Status;
    RequestWorks = Works;
    RequestMade = FALSE;
    HostPoolAllocations = HostPoolFrees = 0;
    Result = PiUpdateIds(&Instance, L"HardwareID", Ids, &Requested);
    HOST_CHECK_MSG(Result == Changed, "%s: returned %d", Name, Result);
    HOST_CHECK_MSG(RequestMade == Changed && Requested == Changed, "%s: requested %d", Name, RequestMade);
    HOST_CHECK_MSG(StoredIds[0] == Stored, "%s: the wrong IDs are stored", Name);
    HOST_CHECK(HostPoolAllocations == HostPoolFrees);
}

int main(void)
{
    Check("the same IDs", OldIds, STATUS_SUCCESS, TRUE, FALSE, L'O');
    Check("other IDs", NewIds, STATUS_SUCCESS, TRUE, TRUE, L'N');
    Check("other IDs, no request", NewIds, STATUS_SUCCESS, FALSE, FALSE, L'O');
    Check("a new device", NewIds, STATUS_OBJECT_NAME_NOT_FOUND, TRUE, FALSE, L'N');
    Check("a failed read", NewIds, STATUS_INSUFFICIENT_RESOURCES, TRUE, FALSE, L'O');
    return HOST_CHECK_DONE();
}
