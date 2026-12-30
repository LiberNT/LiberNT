/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Return the first failed volume arrival and defer its retry
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/storage/mountmgr/device.c"
#include <hostrt.h>

static DEVICE_EXTENSION Extension;
static DEVICE_INFORMATION Offline[2], Retry[2];
static NTSTATUS Result[2];
static ULONG Attempts[2], Released;
static BOOLEAN RemoveSecond, Reenter;

static NTSTATUS CheckVolumes(VOID);

/* A failed query creates a new offline record. Fail only the first attempt
 * so even a rescan that consumes its own retries terminates. */
NTSTATUS
MountMgrMountedDeviceArrival(PDEVICE_EXTENSION Device, PUNICODE_STRING Name, BOOLEAN Manual)
{
    ULONG Index;

    HOST_CHECK(Device == &Extension);
    HOST_CHECK(KeReadStateMutex(&Device->DeviceLock) == 1);
    HOST_CHECK(Name->Length == sizeof(WCHAR));
    Index = Name->Buffer[0] - L'A';
    HOST_CHECK(Index < RTL_NUMBER_OF(Offline));
    if (Index >= RTL_NUMBER_OF(Offline))
        return STATUS_INVALID_PARAMETER;

    HOST_CHECK(Manual == Offline[Index].ManuallyRegistered);
    ++Attempts[Index];
    if (Reenter && Index == 0 && Attempts[0] == 1)
    {
        NTSTATUS Status = CheckVolumes();

        HOST_CHECK(Status == STATUS_SUCCESS);
        HOST_CHECK(Attempts[1] == 0);
    }
    if (Attempts[Index] > 1 || NT_SUCCESS(Result[Index]))
        return STATUS_SUCCESS;

    Retry[Index].SymbolicName = *Name;
    Retry[Index].ManuallyRegistered = Manual;
    Retry[Index].DeviceExtension = Device;
    MmpAcquireDeviceLock(Device);
    if (RemoveSecond && Index == 0)
    {
        PLIST_ENTRY Removed = RemoveHeadList(&Device->OfflineDeviceListHead);

        HOST_CHECK(Removed == &Offline[1].DeviceListEntry);
    }
    InsertTailList(&Device->OfflineDeviceListHead, &Retry[Index].DeviceListEntry);
    MmpReleaseDeviceLock(Device);
    return Result[Index];
}

VOID
MountMgrFreeDeadDeviceInfo(PDEVICE_INFORMATION Device)
{
    HOST_CHECK(KeReadStateMutex(&Extension.DeviceLock) == 1);
    if (RemoveSecond)
        HOST_CHECK(Device == (Released ? &Retry[0] : &Offline[0]));
    else if (Released < 2)
        HOST_CHECK(Device == &Offline[Released]);
    else if (Released == 2 && !NT_SUCCESS(Result[0]))
        HOST_CHECK(Device == &Retry[0]);
    else
        HOST_CHECK(!NT_SUCCESS(Result[1]) && Device == &Retry[1]);
    ++Released;
}

static NTSTATUS CheckVolumes(VOID)
{
    IRP Request = {0};
    NTSTATUS Status;

    MmpAcquireDeviceLock(&Extension);
    Status = MountMgrCheckUnprocessedVolumes(&Extension, &Request);
    HOST_CHECK(KeReadStateMutex(&Extension.DeviceLock) == 1);
    return Status;
}

static VOID PrepareArrivals(NTSTATUS First, NTSTATUS Second)
{
    PLIST_ENTRY Head = &Extension.OfflineDeviceListHead;

    RtlZeroMemory(Offline, sizeof(Offline));
    RtlZeroMemory(Retry, sizeof(Retry));
    Result[0] = First;
    Result[1] = Second;
    Attempts[0] = Attempts[1] = Released = 0;
    KeInitializeMutex(&Extension.DeviceLock, 0);
    InitializeListHead(Head);
    for (ULONG Index = 0; Index < RTL_NUMBER_OF(Offline); ++Index)
    {
        RtlInitUnicodeString(&Offline[Index].SymbolicName, Index == 0 ? L"A" : L"B");
        Offline[Index].ManuallyRegistered = (Index == 0);
        Offline[Index].DeviceExtension = &Extension;
        InsertTailList(Head, &Offline[Index].DeviceListEntry);
    }
}

static VOID TestArrivals(NTSTATUS First, NTSTATUS Second, NTSTATUS Expected)
{
    PLIST_ENTRY Head = &Extension.OfflineDeviceListHead;
    PLIST_ENTRY Previous = Head;
    ULONG Pending = 0;
    NTSTATUS Status;

    PrepareArrivals(First, Second);
    Status = CheckVolumes();
    HOST_CHECK_MSG(Status == Expected, "rescan returned %#x, expected %#x", (unsigned)Status, (unsigned)Expected);
    HOST_CHECK(Attempts[0] == 1 && Attempts[1] == 1);
    HOST_CHECK(Released == 2);
    for (ULONG Index = 0; Index < RTL_NUMBER_OF(Retry); ++Index)
    {
        PLIST_ENTRY Entry = &Retry[Index].DeviceListEntry;

        if (NT_SUCCESS(Result[Index]))
            continue;
        HOST_CHECK(Previous->Flink == Entry && Entry->Blink == Previous);
        Previous = Entry;
        ++Pending;
    }
    HOST_CHECK(Previous->Flink == Head && Head->Blink == Previous);

    Status = CheckVolumes();
    HOST_CHECK(Status == STATUS_SUCCESS);
    HOST_CHECK(Attempts[0] == (NT_SUCCESS(First) ? 1 : 2));
    HOST_CHECK(Attempts[1] == (NT_SUCCESS(Second) ? 1 : 2));
    HOST_CHECK(Released == 2 + Pending);
    HOST_CHECK(Head->Flink == Head && Head->Blink == Head);

    Status = CheckVolumes();
    HOST_CHECK(Status == STATUS_SUCCESS);
    HOST_CHECK(Attempts[0] + Attempts[1] == 2 + Pending && Released == 2 + Pending);
    HOST_CHECK(Head->Flink == Head && Head->Blink == Head);
}

static VOID TestRemovalDuringArrival(VOID)
{
    PLIST_ENTRY Head = &Extension.OfflineDeviceListHead;
    NTSTATUS Status;

    PrepareArrivals(STATUS_DEVICE_NOT_READY, STATUS_SUCCESS);
    RemoveSecond = TRUE;
    Status = CheckVolumes();
    HOST_CHECK(Status == STATUS_DEVICE_NOT_READY);
    HOST_CHECK(Attempts[0] == 1 && Attempts[1] == 0);
    HOST_CHECK(Released == 1);
    HOST_CHECK(Head->Flink == &Retry[0].DeviceListEntry && Head->Blink == Head->Flink);
    HOST_CHECK(Retry[0].DeviceListEntry.Flink == Head && Retry[0].DeviceListEntry.Blink == Head);
    Status = CheckVolumes();
    HOST_CHECK(Status == STATUS_SUCCESS);
    HOST_CHECK(Attempts[0] == 2 && Attempts[1] == 0);
    HOST_CHECK(Released == 2);
    HOST_CHECK(Head->Flink == Head && Head->Blink == Head);
}

int main(void)
{
    /* Windows 11 PE ARM64 28000.1 returned the first error from two
     * synthetic MOUNTDEV clients and queried only failed IDs next time. */
    TestArrivals(STATUS_DEVICE_NOT_READY, STATUS_SUCCESS, STATUS_DEVICE_NOT_READY);
    TestArrivals(STATUS_SUCCESS, STATUS_DEVICE_NOT_READY, STATUS_DEVICE_NOT_READY);
    TestArrivals(STATUS_NO_MEDIA_IN_DEVICE, STATUS_DEVICE_NOT_READY, STATUS_NO_MEDIA_IN_DEVICE);
    TestArrivals(STATUS_SUCCESS, STATUS_SUCCESS, STATUS_SUCCESS);
    Reenter = TRUE;
    TestArrivals(STATUS_DEVICE_NOT_READY, STATUS_SUCCESS, STATUS_DEVICE_NOT_READY);
    Reenter = FALSE;
    TestRemovalDuringArrival();
    return HOST_CHECK_DONE();
}
