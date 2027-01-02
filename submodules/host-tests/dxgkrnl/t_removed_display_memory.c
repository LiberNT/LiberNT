/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Screen memory win32k still maps stays after the display adapter went, until the last mapping goes
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include "drivers/directx/dxgkrnl/display.c"
#include <hostrt.h>

#define SCREEN_SIZE 4096

static DXGKRNL_ADAPTER Adapter;
static DEVICE_OBJECT Device;
static DXGKP_DISPLAY_BRIDGE Bridge;
static PVOID Screens[3];
static ULONG Freed[3], Deleted, Allocated, Released;

VOID
ExFreePoolWithTag(PVOID P, ULONG Tag)
{
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Screens); i++)
    {
        if (P == Screens[i])
        {
            Freed[i]++;
            return;
        }
    }
    Released++;
    ExFreePool(P);
}

VOID
IoDeleteDevice(PDEVICE_OBJECT DeviceObject)
{
    HOST_CHECK(DeviceObject == &Device);
    Deleted++;
}

NTSTATUS
RtlDeleteRegistryValue(ULONG RelativeTo, PCWSTR Path, PCWSTR ValueName)
{
    return STATUS_SUCCESS;
}

NTSTATUS
ZwOpenKey(PHANDLE KeyHandle, ACCESS_MASK DesiredAccess, POBJECT_ATTRIBUTES ObjectAttributes)
{
    return STATUS_OBJECT_NAME_NOT_FOUND;
}

VOID
DxgkpBeginSharedSurfaceMutationLocked(PDXGKRNL_ADAPTER Target)
{
    HOST_CHECK(Target == &Adapter && KeReadStateMutex(&Adapter.SharedPrimaryMutex) == 0);
    Adapter.SharedSurfaceMutationDepth++;
}

VOID
DxgkpEndSharedSurfaceMutationLocked(PDXGKRNL_ADAPTER Target)
{
    HOST_CHECK(Target == &Adapter && Adapter.SharedSurfaceMutationDepth != 0);
    Adapter.SharedSurfaceMutationDepth--;
}

static NTSTATUS
Unmap(PVOID Address, KPROCESSOR_MODE Mode)
{
    VIDEO_MEMORY Request = { Address };
    ULONG Completed = HostCompletedIrps;
    PIRP Irp = HostAllocateIrp(1);
    PIO_STACK_LOCATION Stack = IoGetNextIrpStackLocation(Irp);
    NTSTATUS Status = STATUS_PENDING;

    Stack->MajorFunction = IRP_MJ_DEVICE_CONTROL;
    Stack->Parameters.DeviceIoControl.IoControlCode = IOCTL_VIDEO_UNMAP_VIDEO_MEMORY;
    Stack->Parameters.DeviceIoControl.InputBufferLength = sizeof(Request);
    IoSetNextIrpStackLocation(Irp);
    Irp->RequestorMode = Mode;
    Irp->AssociatedIrp.SystemBuffer = &Request;
    HOST_CHECK(DxgkDisplayDispatchIoctl(&Device, Irp, &Status));
    HOST_CHECK(Status == Irp->IoStatus.Status && HostCompletedIrps == Completed + 1);
    HOST_CHECK(KeGetCurrentIrql() == PASSIVE_LEVEL);
    IoFreeIrp(Irp);
    return Status;
}

static VOID
Retire(ULONG Screen, LONG MapCount)
{
    PDXGKP_RETIRED_SHADOW_FB Retired = ExAllocatePoolZero(NonPagedPool, sizeof(*Retired), TAG_DXGK_DISPLAY);

    Retired->Fb = Screens[Screen];
    Retired->MapCount = MapCount;
    Retired->Next = Adapter.RetiredShadowFbs;
    Adapter.RetiredShadowFbs = Retired;
    Allocated++;
}

static VOID
Start(LONG MapCount)
{
    ULONG i;

    RtlZeroMemory(&Adapter, sizeof(Adapter));
    RtlZeroMemory(&Bridge, sizeof(Bridge));
    KeInitializeMutex(&Adapter.SharedPrimaryMutex, 0);
    KeInitializeMutex(&Adapter.PresentLifecycleMutex, 0);
    Bridge.Signature = DXGKP_DISPLAY_BRIDGE_SIGNATURE;
    Bridge.DeviceObject = &Device;
    Bridge.Adapter = &Adapter;
    ExInitializeRundownProtection(&Bridge.Rundown);
    KeInitializeSpinLock(&Bridge.DetachLock);
    KeInitializeMutex(&Bridge.LeaveMutex, 0);
    Device.DeviceType = FILE_DEVICE_VIDEO;
    Device.DeviceExtension = &Bridge;
    Adapter.DisplayBridge = &Bridge;
    for (i = 0; i < RTL_NUMBER_OF(Screens); i++)
    {
        if (Screens[i] != NULL)
            ExFreePool(Screens[i]);
        Screens[i] = ExAllocatePoolZero(NonPagedPool, SCREEN_SIZE, TAG_DXGK_DISPLAY);
        Freed[i] = 0;
    }
    Deleted = 0;
    Adapter.ShadowFb = Screens[0];
    Adapter.ShadowFbSize = SCREEN_SIZE;
    Adapter.ShadowFbPoolOwned = TRUE;
    Adapter.ShadowFbMapCount = MapCount;
}

static VOID
Remove(VOID)
{
    ULONG Before = HostPoolAllocations;

    DxgkDisplayUnregister(&Adapter);
    Allocated += HostPoolAllocations - Before;
    HOST_CHECK(Adapter.DisplayBridge == NULL && Adapter.ShadowFb == NULL && Adapter.RetiredShadowFbs == NULL);
    HOST_CHECK(Adapter.ShadowFbMapCount == 0 && !Adapter.ShadowFbPoolOwned);
    HOST_CHECK(Deleted == 1 && KeReadStateMutex(&Adapter.SharedPrimaryMutex) == 1);
    HOST_CHECK(Adapter.SharedSurfaceMutationDepth == 0);
}

int
main(void)
{
    DxgkDisplayInitializeGlobals();

    Start(1);
    Remove();
    HOST_CHECK_MSG(Freed[0] == 0, "the adapter took the screen win32k draws the pointer on");
    HOST_CHECK_MSG(Unmap(Screens[0], KernelMode) == STATUS_SUCCESS, "win32k cannot unmap the screen of an adapter that went");
    HOST_CHECK_MSG(Freed[0] == 1, "the screen is freed %u times", Freed[0]);
    HOST_CHECK(Unmap(Screens[0], KernelMode) == STATUS_DEVICE_REMOVED && Freed[0] == 1);

    Start(2);
    Remove();
    HOST_CHECK(Unmap(Screens[0], KernelMode) == STATUS_SUCCESS);
    HOST_CHECK_MSG(Freed[0] == 0, "the first unmap took the screen from the second mapping");
    HOST_CHECK(Unmap(Screens[0], KernelMode) == STATUS_SUCCESS);
    HOST_CHECK_MSG(Freed[0] == 1, "the screen is freed %u times", Freed[0]);

    /* Two modes before the last one are still mapped */
    Start(1);
    Retire(1, 1);
    Retire(2, 2);
    Remove();
    HOST_CHECK_MSG(Freed[0] + Freed[1] + Freed[2] == 0, "a screen of an earlier mode went with the adapter");
    HOST_CHECK(Unmap(Screens[1], KernelMode) == STATUS_SUCCESS);
    HOST_CHECK(Freed[0] == 0 && Freed[1] == 1 && Freed[2] == 0);
    HOST_CHECK(Unmap(Screens[2], KernelMode) == STATUS_SUCCESS);
    HOST_CHECK(Freed[0] == 0 && Freed[1] == 1 && Freed[2] == 0);
    HOST_CHECK(Unmap(Screens[0], KernelMode) == STATUS_SUCCESS);
    HOST_CHECK(Unmap(Screens[2], KernelMode) == STATUS_SUCCESS);
    HOST_CHECK(Freed[0] == 1 && Freed[1] == 1 && Freed[2] == 1);

    Start(0);
    Remove();
    HOST_CHECK_MSG(Freed[0] == 1, "a screen nobody maps is freed %u times", Freed[0]);
    HOST_CHECK(Unmap(Screens[0], KernelMode) == STATUS_DEVICE_REMOVED && Freed[0] == 1);

    Start(1);
    Remove();
    HOST_CHECK(Unmap(Screens[0], UserMode) == STATUS_ACCESS_DENIED && Freed[0] == 0);
    HOST_CHECK(Unmap(Screens[1], KernelMode) == STATUS_DEVICE_REMOVED && Freed[0] == 0 && Freed[1] == 0);
    HOST_CHECK(Unmap(NULL, KernelMode) == STATUS_DEVICE_REMOVED && Freed[0] == 0);
    HOST_CHECK(Unmap(Screens[0], KernelMode) == STATUS_SUCCESS && Freed[0] == 1);

    /* The display device serves the next adapter while win32k still maps the screen of the one before */
    Start(1);
    Remove();
    ExReInitializeRundownProtection(&Bridge.Rundown);
    Bridge.RemovePending = 0;
    Bridge.Adapter = &Adapter;
    Adapter.DisplayBridge = &Bridge;
    Adapter.ShadowFb = Screens[1];
    Adapter.ShadowFbPoolOwned = TRUE;
    Adapter.ShadowFbMapCount = 1;
    HOST_CHECK(Unmap(Screens[0], KernelMode) == STATUS_SUCCESS);
    HOST_CHECK_MSG(Freed[0] == 1, "the screen before is freed %u times", Freed[0]);
    HOST_CHECK(Adapter.ShadowFb == Screens[1] && Adapter.ShadowFbMapCount == 1 && Freed[1] == 0);
    Deleted = 0;
    Remove();
    HOST_CHECK(Unmap(Screens[1], KernelMode) == STATUS_SUCCESS && Freed[1] == 1);

    /* Without memory to note the mapping the screen stays for good */
    Start(1);
    HostPoolFailAfter = 0;
    Remove();
    HOST_CHECK(Unmap(Screens[0], KernelMode) == STATUS_DEVICE_REMOVED && Freed[0] == 0);
    HOST_CHECK_MSG(Allocated == Released, "%u notes about mappings, %u freed", Allocated, Released);
    return HOST_CHECK_DONE();
}
