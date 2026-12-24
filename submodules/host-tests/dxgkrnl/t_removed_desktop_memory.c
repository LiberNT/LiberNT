/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The desktop memory win32k has mapped outlives the adapter that is removed under it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/directx/dxgkrnl/display.c"
#include <hostrt.h>

enum { CURRENT, RETIRED, OLDER, BUFFERS };

static DXGKRNL_ADAPTER Adapter;
static PDXGKP_DISPLAY_BRIDGE Bridge;
static DEVICE_OBJECT Device;
static PVOID Buffers[BUFFERS];
static ULONG Freed[BUFFERS], Deleted;
static BOOLEAN RemoveOnWait;

VOID
ExFreePoolWithTag(PVOID Memory, ULONG Tag)
{
    ULONG i;

    for (i = 0; i < BUFFERS; i++)
    {
        if (Memory != Buffers[i] || Memory == NULL)
            continue;
        HOST_CHECK_MSG(++Freed[i] == 1, "buffer %u is freed %u times", i, Freed[i]);
        return;
    }
    ExFreePool(Memory);
}

VOID IoDeleteDevice(PDEVICE_OBJECT Object) { HOST_CHECK(Object == &Device); Deleted++; }
VOID DxgkpBeginSharedSurfaceMutationLocked(PDXGKRNL_ADAPTER a) { HOST_CHECK(KeReadStateMutex(&a->SharedPrimaryMutex) != 1); }
VOID DxgkpEndSharedSurfaceMutationLocked(PDXGKRNL_ADAPTER a) { }
NTSTATUS NTAPI RtlDeleteRegistryValue(ULONG RelativeTo, PCWSTR Path, PCWSTR Name) { return STATUS_SUCCESS; }
NTSTATUS NTAPI ZwOpenKey(PHANDLE Key, ACCESS_MASK Access, POBJECT_ATTRIBUTES Attributes) { return STATUS_OBJECT_NAME_NOT_FOUND; }

NTSTATUS NTAPI
KeWaitForSingleObject(PVOID Object, KWAIT_REASON Reason, KPROCESSOR_MODE Mode, BOOLEAN Alertable, PLARGE_INTEGER Timeout)
{
    PDISPATCHER_HEADER Header = Object;

    if (Header->Type == MutantObject)
    {
        HOST_CHECK(Header->SignalState == 1);
        Header->SignalState = 0;
        return STATUS_SUCCESS;
    }
    if (RemoveOnWait)
    {
        RemoveOnWait = FALSE;
        Adapter.DisplayBridge = Bridge;
        DxgkDisplayUnregister(&Adapter);
    }
    HOST_CHECK_MSG(Header->SignalState != 0, "a wait that never ends");
    return STATUS_SUCCESS;
}

LONG NTAPI
KeReleaseMutex(PRKMUTEX Mutex, BOOLEAN Wait)
{
    HOST_CHECK(Mutex->Header.SignalState == 0);
    Mutex->Header.SignalState = 1;
    return 0;
}

static VOID
Start(LONG CurrentMaps, LONG RetiredMaps, LONG OlderMaps)
{
    LONG Maps[BUFFERS] = { CurrentMaps, RetiredMaps, OlderMaps };
    ULONG i;

    RtlZeroMemory(&Adapter, sizeof(Adapter));
    RtlZeroMemory(&Device, sizeof(Device));
    RtlZeroMemory(Freed, sizeof(Freed));
    Deleted = 0;
    KeInitializeMutex(&Adapter.SharedPrimaryMutex, 0);
    KeInitializeMutex(&Adapter.PresentLifecycleMutex, 0);
    Device.DeviceType = FILE_DEVICE_VIDEO;
    Device.DeviceExtension = Bridge;
    DxgkpDisplayInitializeBridge(Bridge, &Device, 1);
    Bridge->Adapter = &Adapter;
    Adapter.DisplayBridge = Bridge;
    Adapter.ShadowFb = Buffers[CURRENT];
    Adapter.ShadowFbSize = 0x1000;
    Adapter.ShadowFbPitch = 0x100;
    Adapter.ShadowFbPoolOwned = TRUE;
    Adapter.ShadowFbMapCount = CurrentMaps;
    for (i = RETIRED; i < BUFFERS; i++)
    {
        PDXGKP_RETIRED_SHADOW_FB Old;

        if (Maps[i] == 0)
            continue;
        Old = ExAllocatePoolZero(NonPagedPool, sizeof(*Old), TAG_DXGK_DISPLAY);
        Old->Fb = Buffers[i];
        Old->MapCount = Maps[i];
        Old->Next = Adapter.RetiredShadowFbs;
        Adapter.RetiredShadowFbs = Old;
    }
}

static NTSTATUS
Unmap(PVOID Memory)
{
    VIDEO_MEMORY Request = { Memory };
    PIRP Irp = HostAllocateIrp(1);
    PIO_STACK_LOCATION Stack = IoGetNextIrpStackLocation(Irp);
    ULONG Completed = HostCompletedIrps;
    NTSTATUS Status;

    Stack->Parameters.DeviceIoControl.IoControlCode = IOCTL_VIDEO_UNMAP_VIDEO_MEMORY;
    Stack->Parameters.DeviceIoControl.InputBufferLength = sizeof(Request);
    IoSetNextIrpStackLocation(Irp);
    Irp->AssociatedIrp.SystemBuffer = &Request;
    Status = DxgkpDisplayDispatch(Bridge, Irp);
    HOST_CHECK(Irp->IoStatus.Status == Status && HostCompletedIrps == Completed + 1);
    IoFreeIrp(Irp);
    return Status;
}

static VOID
Remove(VOID)
{
    DxgkDisplayUnregister(&Adapter);
    HOST_CHECK(Adapter.DisplayBridge == NULL && Adapter.ShadowFb == NULL && Adapter.RetiredShadowFbs == NULL);
    HOST_CHECK(Adapter.ShadowFbMapCount == 0 && !Adapter.ShadowFbPoolOwned);
    HOST_CHECK(Deleted == 1);
}

static VOID
RunMapped(LONG CurrentMaps, LONG RetiredMaps, LONG OlderMaps)
{
    LONG Maps[BUFFERS] = { CurrentMaps, RetiredMaps, OlderMaps };
    ULONG i;
    LONG n;

    Start(CurrentMaps, RetiredMaps, OlderMaps);
    Remove();
    for (i = 0; i < BUFFERS; i++)
        HOST_CHECK_MSG(Freed[i] == (i == CURRENT && Maps[i] == 0), "%d %d %d: buffer %u freed %u times by the removal", CurrentMaps, RetiredMaps, OlderMaps, i, Freed[i]);
    HOST_CHECK(Unmap(NULL) == STATUS_DEVICE_REMOVED);
    HOST_CHECK(Unmap(&Device) == STATUS_DEVICE_REMOVED);
    for (i = 0; i < BUFFERS; i++)
    {
        for (n = 0; n < Maps[i]; n++)
        {
            HOST_CHECK_MSG(Freed[i] == 0, "%d %d %d: buffer %u is freed with %d mappings", CurrentMaps, RetiredMaps, OlderMaps, i, Maps[i] - n);
            HOST_CHECK_MSG(Unmap(Buffers[i]) == STATUS_SUCCESS, "%d %d %d: buffer %u, mapping %d", CurrentMaps, RetiredMaps, OlderMaps, i, n);
        }
        HOST_CHECK_MSG(Freed[i] == (i == CURRENT || Maps[i] != 0), "%d %d %d: buffer %u freed %u times in the end", CurrentMaps, RetiredMaps, OlderMaps, i, Freed[i]);
        HOST_CHECK(Unmap(Buffers[i]) == STATUS_DEVICE_REMOVED);
    }
}

static VOID
RunUnmapDuringRemoval(VOID)
{
    Start(1, 0, 0);
    DxgkpCloseDisplayBridge(&Adapter, Bridge);
    RemoveOnWait = TRUE;
    HOST_CHECK_MSG(Unmap(Buffers[CURRENT]) == STATUS_SUCCESS, "the mapping is dropped during the removal");
    if (RemoveOnWait)
    {
        RemoveOnWait = FALSE;
        Adapter.DisplayBridge = Bridge;
        DxgkDisplayUnregister(&Adapter);
    }
    HOST_CHECK_MSG(Freed[CURRENT] == 1, "freed %u times", Freed[CURRENT]);
}

int
main(void)
{
    ULONG i;

    Bridge = calloc(1, sizeof(*Bridge));
    for (i = 0; i < BUFFERS; i++)
        Buffers[i] = calloc(1, 0x1000);
    DxgkDisplayInitializeGlobals();
    RunMapped(0, 0, 0);
    RunMapped(1, 0, 0);
    RunMapped(2, 0, 0);
    RunMapped(0, 1, 0);
    RunMapped(1, 1, 0);
    RunMapped(2, 1, 3);
    RunUnmapDuringRemoval();
    for (i = 0; i < BUFFERS; i++)
        free(Buffers[i]);
    free(Bridge);
    return HOST_CHECK_DONE();
}
