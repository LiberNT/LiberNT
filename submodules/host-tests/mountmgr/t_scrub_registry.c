/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     MountMgrScrubRegistry restarts enumeration after deleting a stale value
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/storage/mountmgr/device.c"
#include <hostrt.h>
#include <stdlib.h>

#define MAX_VALUES 8

PWSTR DatabasePath = L"DB";

static struct { WCHAR Name[40]; UCHAR Data[8]; ULONG Length; ULONG Type; } Values[MAX_VALUES];
static int ValueCount, QueryCalls, DeleteCalls;
static NTSTATUS DeleteStatus = STATUS_SUCCESS;
static int DeleteFailures;

static VOID AddValue(PCWSTR Name, ULONG Type, const UCHAR *Data, ULONG Length)
{
    wcscpy(Values[ValueCount].Name, Name);
    memcpy(Values[ValueCount].Data, Data, Length);
    Values[ValueCount].Length = Length;
    Values[ValueCount].Type = Type;
    ValueCount++;
}

/*
 * Match the registry enumerator's value-index contract: after a callback
 * returns success, the next pass uses the next live index.  If the callback
 * deleted the current value, the following value has shifted into that index
 * and is not visited by this pass.
 */
NTSTATUS NTAPI RtlQueryRegistryValues(ULONG RelativeTo, PCWSTR Path, PRTL_QUERY_REGISTRY_TABLE QueryTable, PVOID Context,
                                      PVOID Environment)
{
    ULONG Index = 0;

    ++QueryCalls;
    while (Index < (ULONG)ValueCount)
    {
        NTSTATUS Status = QueryTable[0].QueryRoutine(Values[Index].Name, Values[Index].Type, Values[Index].Data,
                                                     Values[Index].Length, Context, QueryTable[0].EntryContext);
        if (!NT_SUCCESS(Status))
            return Status;
        Index++;
    }
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI RtlDeleteRegistryValue(ULONG RelativeTo, PCWSTR Path, PCWSTR ValueName)
{
    int i;

    ++DeleteCalls;
    if (DeleteFailures > 0)
    {
        DeleteFailures--;
        return DeleteStatus;
    }
    for (i = 0; i < ValueCount; i++)
    {
        if (!wcscmp(Values[i].Name, ValueName))
        {
            memmove(&Values[i], &Values[i + 1], (ValueCount - i - 1) * sizeof(Values[0]));
            ValueCount--;
            return STATUS_SUCCESS;
        }
    }
    return STATUS_OBJECT_NAME_NOT_FOUND;
}

static UCHAR LiveId[4] = { 1, 2, 3, 4 };
static UCHAR StaleId[4] = { 9, 9, 9, 9 };
static UCHAR StaleId2[4] = { 8, 8, 8, 8 };
static UCHAR UniqueIdBuffer[sizeof(MOUNTDEV_UNIQUE_ID) + 4];
static DEVICE_EXTENSION Extension;
static DEVICE_INFORMATION Information;

static VOID Reset(VOID)
{
    ValueCount = QueryCalls = DeleteCalls = 0;
    DeleteStatus = STATUS_SUCCESS;
    DeleteFailures = 0;
    RtlZeroMemory(&Extension, sizeof(Extension));
    RtlZeroMemory(&Information, sizeof(Information));
    InitializeListHead(&Extension.DeviceListHead);
    ((PMOUNTDEV_UNIQUE_ID)UniqueIdBuffer)->UniqueIdLength = sizeof(LiveId);
    memcpy(((PMOUNTDEV_UNIQUE_ID)UniqueIdBuffer)->UniqueId, LiveId, sizeof(LiveId));
    Information.UniqueId = (PMOUNTDEV_UNIQUE_ID)UniqueIdBuffer;
    InsertTailList(&Extension.DeviceListHead, &Information.DeviceListEntry);

    AddValue(L"\\DosDevices\\L:", REG_BINARY, LiveId, sizeof(LiveId));
    AddValue(L"\\DosDevices\\S:", REG_BINARY, StaleId, sizeof(StaleId));
    AddValue(L"\\DosDevices\\T:", REG_BINARY, StaleId2, sizeof(StaleId2));
}

int main(void)
{
    NTSTATUS Status;

    Reset();
    Status = MountMgrScrubRegistry(&Extension);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "scrubbing the registry failed with 0x%x", Status);
    HOST_CHECK_MSG(ValueCount == 1 && !wcscmp(Values[0].Name, L"\\DosDevices\\L:"),
                   "scrubbing left %d values including a stale or missing live link", ValueCount);
    HOST_CHECK_MSG(DeleteCalls == 2, "scrubbing made %d deletions instead of removing both stale links", DeleteCalls);

    Reset();
    DeleteStatus = STATUS_ACCESS_DENIED;
    DeleteFailures = 1;
    Status = MountMgrScrubRegistry(&Extension);
    HOST_CHECK_MSG(!NT_SUCCESS(Status), "a deletion failure was reported as a successful scrub");
    HOST_CHECK_MSG(QueryCalls == 1, "a deletion failure restarted the enumeration %d times", QueryCalls);
    return HOST_CHECK_DONE();
}
