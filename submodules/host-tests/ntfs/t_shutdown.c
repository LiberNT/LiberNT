/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Flush each mounted volume on shutdown and release all device references
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/filesystems/ntfs_new/ntfsinit.c"
#include "drivers/filesystems/ntfs_new/pnp.c"
#include <hostrt.h>

static DEVICE_OBJECT Control, A, B, Starting, Removed;
static PDEVICE_OBJECT Devices[] = { &Control, &A, &Starting, &Removed, &B };
static VolumeContextBlock First, Second;
static FILE_OBJECT Stream;
static ULONG GrowingCalls, Enumerations, GlobalFlushes, Order;
static BOOLEAN FailAllocation, Grow, EmptyList, SpinHeld, Waited, RemovedAfterWait;
static NTSTATUS WriteStatus, DiskStatus, EnumerationError;
static enum { DuringNothing, DuringFlush, DuringRetry, DuringMedia } RemoveDuring;

VOID FASTCALL ExfAcquirePushLockExclusive(PEX_PUSH_LOCK Lock) { HOST_CHECK(Lock == &First.MetadataGate); }
VOID FASTCALL ExfReleasePushLockExclusive(PEX_PUSH_LOCK Lock) { HOST_CHECK(Lock == &First.MetadataGate); }
VOID NTAPI IoAcquireVpbSpinLock(PKIRQL Irql) { HOST_CHECK(!SpinHeld); SpinHeld = TRUE; *Irql = KeGetCurrentIrql(); }
VOID NTAPI IoReleaseVpbSpinLock(KIRQL Irql) { HOST_CHECK(SpinHeld && Irql == KeGetCurrentIrql()); SpinHeld = FALSE; }

/* As the kernel does: the list and the count, one reference for each device in the list */
NTSTATUS NTAPI IoEnumerateDeviceObjectList(PDRIVER_OBJECT Driver, PDEVICE_OBJECT *List, ULONG Bytes, PULONG Count)
{
    ULONG Index, Capacity = List ? Bytes / sizeof(*List) : 0;

    HOST_CHECK(Driver == NtfsDriverObject && (List != NULL || Bytes == 0));
    Enumerations++;
    if (EnumerationError && List)
        return EnumerationError;
    if (EmptyList)
        *Count = 0;
    else if (GrowingCalls)
    {
        GrowingCalls--;
        *Count = Capacity + 1;
    }
    else
        *Count = Grow && !Bytes ? 4 : 5;
    if (!List)
        return *Count ? STATUS_BUFFER_TOO_SMALL : STATUS_SUCCESS;
    for (Index = 0; Index < Capacity && Index < *Count; Index++)
    {
        List[Index] = Index < 5 ? Devices[Index] : &Starting;
        List[Index]->ReferenceCount++;
    }
    return *Count > Capacity ? STATUS_BUFFER_TOO_SMALL : STATUS_SUCCESS;
}

LONG_PTR FASTCALL ObfDereferenceObject(PVOID Object)
{
    PDEVICE_OBJECT Device = Object;

    HOST_CHECK(Device->ReferenceCount > 0);
    return --Device->ReferenceCount;
}

static VOID Remove(ULONG Moment)
{
    if (RemoveDuring == Moment)
        First.DeviceRemoved = First.Dismounted = TRUE;
}

NTSTATUS NtfsDiskFlushKm(VOID) { GlobalFlushes++; return STATUS_SUCCESS; }

NTSTATUS NtfsFlushVolume(PVolumeContextBlock VolCB, BOOLEAN Purge)
{
    HOST_CHECK(!Purge && KeAreApcsDisabled());
    HOST_CHECK(VolCB->FileWrites.Count == 2 && VolCB->ShutdownFlushes.Count == 2);
    Order = Order * 10 + (VolCB == &First ? 1 : 3);
    if (VolCB == &Second)
        return STATUS_SUCCESS;
    Remove(DuringFlush);
    return WriteStatus;
}

NTSTATUS NtfsSettleVolume(PVolumeContextBlock VolCB)
{
    if (VolCB->DeviceRemoved)
        return STATUS_VOLUME_DISMOUNTED;
    Order = Order * 10 + (VolCB == &First ? 7 : 8);
    return STATUS_SUCCESS;
}

NTSTATUS NtfsDiskFlushVolumeKm(PDEVICE_OBJECT Device)
{
    if (Device == &A)
        Remove(DuringRetry);
    Order = Order * 10 + (Device == &A ? 5 : 6);
    return STATUS_SUCCESS;
}

NTSTATUS NtfsDiskFlushMediaKm(PDEVICE_OBJECT Device)
{
    PVolumeContextBlock VolCB = Device->DeviceExtension;

    HOST_CHECK(VolCB->FileWrites.Count == 2 && VolCB->ShutdownFlushes.Count == 2);
    if (Device == &A)
        Remove(DuringMedia);
    Order = Order * 10 + (Device == &A ? 2 : 4);
    return DiskStatus;
}

VOID FASTCALL ExWaitForRundownProtectionRelease(PEX_RUNDOWN_REF RunRef)
{
    HOST_CHECK(!First.VolumeStateMutex.Owner && !SpinHeld);
    HOST_CHECK(First.DeviceRemoved && First.Dismounted);
    HOST_CHECK(!(A.Vpb->Flags & (VPB_MOUNTED | VPB_DIRECT_WRITES_ALLOWED)));
    HOST_CHECK(RunRef == &First.ShutdownFlushes && RunRef->Count == 2);
    Waited = TRUE;
    RunRef->Count = 1;
}

VOID NtfsUsnDismountVolume(PVolumeContextBlock VolCB) { HOST_CHECK(VolCB == &First); RemovedAfterWait = Waited; }

static VOID Check(PDEVICE_OBJECT Device, NTSTATUS Expected, ULONG Events)
{
    PIRP Irp = HostAllocateIrp(1);
    LONG Allocated = HostPoolAllocations - HostPoolFrees;
    ULONG Completed = HostCompletedIrps, Index;
    NTSTATUS Status;

    Order = 0;
    Irp->IoStatus.Information = 123;
    HostPoolFailAfter = FailAllocation ? 0 : -1;
    Status = NtfsFsdShutdown(Device, Irp);
    HostPoolFailAfter = -1;
    HOST_CHECK_MSG(Status == Expected, "expected 0x%08x, got 0x%08x", Expected, Status);
    HOST_CHECK(Irp->IoStatus.Status == Status && Irp->IoStatus.Information == 0);
    HOST_CHECK(HostCompletedIrps == Completed + 1 && !KeAreApcsDisabled());
    HOST_CHECK_MSG(Order == Events, "expected order %u, got %u", Events, Order);
    HOST_CHECK(HostPoolAllocations - HostPoolFrees == Allocated);
    for (Index = 0; Index < RTL_NUMBER_OF(Devices); Index++)
        HOST_CHECK(Devices[Index]->ReferenceCount == 0);
    IoFreeIrp(Irp);
}

int main(void)
{
    static VolumeContextBlock Gone;
    static VPB Vpb = { .Flags = VPB_MOUNTED | VPB_DIRECT_WRITES_ALLOWED | VPB_PERSISTENT };

    NtfsDiskFileSystemDeviceObject = &Control;
    ExInitializeResourceLite(&First.MetadataResource);
    ExInitializeFastMutex(&First.VolumeStateMutex);
    First.StreamFileObject = Second.StreamFileObject = &Stream;
    A.DeviceExtension = &First;
    B.DeviceExtension = &Second;
    First.StorageDevice = &A;
    Second.StorageDevice = &B;
    Starting.Flags = DO_DEVICE_INITIALIZING;
    Removed.DeviceExtension = &Gone;
    Gone.Dismounted = 1;
    Check(&A, STATUS_SUCCESS, 172);
    EmptyList = 1;
    Check(&Control, STATUS_SUCCESS, 0);
    HOST_CHECK(!GlobalFlushes);
    EmptyList = 0;
    EnumerationError = STATUS_IO_DEVICE_ERROR;
    Check(&Control, STATUS_IO_DEVICE_ERROR, 0);
    HOST_CHECK(GlobalFlushes == 1);
    EnumerationError = GlobalFlushes = 0;
    Grow = 1;
    Check(&Control, STATUS_SUCCESS, 172384);
    DiskStatus = STATUS_IO_DEVICE_ERROR;
    Check(&Control, STATUS_IO_DEVICE_ERROR, 172384);
    WriteStatus = STATUS_DISK_FULL;
    Check(&Control, STATUS_DISK_FULL, 152384);
    WriteStatus = DiskStatus = STATUS_SUCCESS;
    First.ShutdownFlushes.Count = 1;
    Check(&Control, STATUS_SUCCESS, 384);
    HOST_CHECK(First.ShutdownFlushes.Count == 1 && !Second.ShutdownFlushes.Count && !Gone.ShutdownFlushes.Count);
    First.ShutdownFlushes.Count = 0;
    First.FileWrites.Count = 1;
    Check(&Control, STATUS_DEVICE_BUSY, 384);
    HOST_CHECK(First.FileWrites.Count == 1 && !Second.FileWrites.Count && !Gone.FileWrites.Count);
    FailAllocation = TRUE;
    GlobalFlushes = 0;
    Check(&Control, STATUS_INSUFFICIENT_RESOURCES, 0);
    HOST_CHECK(GlobalFlushes == 1);
    FailAllocation = FALSE;
    GlobalFlushes = Enumerations = 0;
    First.FileWrites.Count = 0;
    GrowingCalls = 7;
    Check(&Control, STATUS_SUCCESS, 172384);
    HOST_CHECK(Enumerations == 8 && !GlobalFlushes);
    Enumerations = 0;
    GrowingCalls = 9;
    Check(&Control, STATUS_BUFFER_TOO_SMALL, 0);
    HOST_CHECK(Enumerations == 8 && GlobalFlushes == 1);
    GrowingCalls = 0;
    Grow = 0;
    WriteStatus = STATUS_VOLUME_DISMOUNTED;
    Check(&Control, STATUS_VOLUME_DISMOUNTED, 1384);
    HOST_CHECK(!First.FileWrites.Count && !First.ShutdownFlushes.Count);
    WriteStatus = STATUS_SUCCESS;
    RemoveDuring = DuringFlush;
    Check(&Control, STATUS_VOLUME_DISMOUNTED, 1384);
    HOST_CHECK(!First.FileWrites.Count && !First.ShutdownFlushes.Count);
    First.DeviceRemoved = First.Dismounted = 0;
    WriteStatus = STATUS_DISK_FULL;
    Check(&Control, STATUS_DISK_FULL, 1384);
    First.DeviceRemoved = First.Dismounted = 0;
    RemoveDuring = DuringRetry;
    Check(&Control, STATUS_DISK_FULL, 15384);
    First.DeviceRemoved = First.Dismounted = 0;
    WriteStatus = STATUS_SUCCESS;
    RemoveDuring = DuringMedia;
    Check(&Control, STATUS_VOLUME_DISMOUNTED, 172384);
    HOST_CHECK(!First.FileWrites.Count && !First.ShutdownFlushes.Count);
    First.DeviceRemoved = First.Dismounted = 0;
    DiskStatus = STATUS_IO_DEVICE_ERROR;
    Check(&Control, STATUS_IO_DEVICE_ERROR, 172384);
    DiskStatus = STATUS_SUCCESS;
    RemoveDuring = 0;
    Check(&Control, STATUS_SUCCESS, 384);
    First.DeviceRemoved = First.Dismounted = 0;
    A.Vpb = &Vpb;
    First.ShutdownFlushes.Count = 2;
    NtfsMarkVolumeRemoved(&A, &First);
    HOST_CHECK(Waited && RemovedAfterWait);
    HOST_CHECK(First.DeviceRemoved && First.Dismounted);
    HOST_CHECK(Vpb.Flags == VPB_PERSISTENT);
    return HOST_CHECK_DONE();
}
