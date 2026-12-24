/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The drivers of the device the system boots from are told that it is in the boot path
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/io/iomgr/ioarcname.c"
#if __has_include("ntos/io/iomgr/iobootpath.c")
#include "ntos/io/iomgr/iobootpath.c"
#endif
#include <hostrt.h>

static ULONG_PTR FileType;
POBJECT_TYPE IoFileObjectType = (POBJECT_TYPE)&FileType;
static DEVICE_OBJECT Volume, Filter;
static FILE_OBJECT VolumeFile = { .DeviceObject = &Volume };
static LOADER_PARAMETER_BLOCK Loader = { .ArcBootDeviceName = "multi(0)disk(0)rdisk(0)partition(1)" };
static ULONG Notices, References;
static NTSTATUS Answer;
static BOOLEAN Later;
static PIRP PendingIrp;

PDEVICE_OBJECT NTAPI IoGetAttachedDeviceReference(PDEVICE_OBJECT DeviceObject)
{
    HOST_CHECK_MSG(DeviceObject == &Volume, "device %p was looked up", DeviceObject);
    References++;
    return &Filter;
}

LONG_PTR FASTCALL ObfDereferenceObject(PVOID Object)
{
    if (Object == &VolumeFile)
        return 0;
    HOST_CHECK_MSG(Object == &Filter && References == 1, "object %p was released", Object);
    return --References;
}

NTSTATUS NTAPI ZwOpenFile(PHANDLE FileHandle, ACCESS_MASK DesiredAccess, POBJECT_ATTRIBUTES ObjectAttributes,
                          PIO_STATUS_BLOCK IoStatusBlock, ULONG ShareAccess, ULONG OpenOptions)
{
    *FileHandle = (HANDLE)1;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwClose(HANDLE Handle)
{
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ObReferenceObjectByHandle(HANDLE Handle, ACCESS_MASK DesiredAccess, POBJECT_TYPE ObjectType,
                                         KPROCESSOR_MODE AccessMode, PVOID *Object,
                                         POBJECT_HANDLE_INFORMATION HandleInformation)
{
    *Object = &VolumeFile;
    return STATUS_SUCCESS;
}

BOOLEAN NTAPI IoInitializeDedicatedCrashDump(PFILE_OBJECT FileObject)
{
    return TRUE;
}

PIRP NTAPI IoBuildSynchronousFsdRequest(ULONG MajorFunction, PDEVICE_OBJECT DeviceObject, PVOID Buffer, ULONG Length,
                                        PLARGE_INTEGER StartingOffset, PKEVENT Event, PIO_STATUS_BLOCK IoStatusBlock)
{
    PIRP Irp = IoAllocateIrp(DeviceObject->StackSize, FALSE);

    if (Irp == NULL)
        return NULL;
    IoGetNextIrpStackLocation(Irp)->MajorFunction = (UCHAR)MajorFunction;
    Irp->UserEvent = Event;
    Irp->UserIosb = IoStatusBlock;
    return Irp;
}

static VOID Complete(PIRP Irp)
{
    *Irp->UserIosb = Irp->IoStatus;
    KeSetEvent(Irp->UserEvent, IO_NO_INCREMENT, FALSE);
}

NTSTATUS NTAPI KeWaitForSingleObject(PVOID Object, KWAIT_REASON WaitReason, KPROCESSOR_MODE WaitMode,
                                     BOOLEAN Alertable, PLARGE_INTEGER Timeout)
{
    if (PendingIrp != NULL)
        Complete(PendingIrp);
    PendingIrp = NULL;
    HOST_CHECK_MSG(((PKEVENT)Object)->Header.SignalState != 0, "the wait would block");
    return STATUS_SUCCESS;
}

NTSTATUS FASTCALL IofCallDriver(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    PIO_STACK_LOCATION Stack = IoGetNextIrpStackLocation(Irp);

    Notices++;
    HOST_CHECK_MSG(DeviceObject == &Filter, "device %p was told, not the top of the stack", DeviceObject);
    HOST_CHECK(Stack->MajorFunction == IRP_MJ_PNP && Stack->MinorFunction == IRP_MN_DEVICE_USAGE_NOTIFICATION);
    HOST_CHECK(Stack->Parameters.UsageNotification.Type == DeviceUsageTypeBoot);
    HOST_CHECK(Stack->Parameters.UsageNotification.InPath == TRUE);
    HOST_CHECK_MSG(Irp->IoStatus.Status == STATUS_NOT_SUPPORTED, "the request starts with 0x%08x", Irp->IoStatus.Status);
    Irp->IoStatus.Status = Answer;
    if (Later)
    {
        PendingIrp = Irp;
        return STATUS_PENDING;
    }
    Complete(Irp);
    return Answer;
}

static VOID Check(NTSTATUS Expected, BOOLEAN Pends)
{
    Volume.Flags = 0;
    Notices = 0;
    Answer = Expected;
    Later = Pends;
    IopMarkBootPartition(&Loader);
    HOST_CHECK(Volume.Flags & DO_SYSTEM_BOOT_PARTITION);
    HOST_CHECK_MSG(Notices == 1, "the boot device's drivers were told %u times", Notices);
    HOST_CHECK_MSG(References == 0 && PendingIrp == NULL, "%u references are held", References);
}

int main(void)
{
    Volume.StackSize = 1;
    Filter.StackSize = 2;
    Check(STATUS_SUCCESS, FALSE);
    Check(STATUS_SUCCESS, TRUE);
    Check(STATUS_NOT_SUPPORTED, FALSE);
    Check(STATUS_NOT_SUPPORTED, TRUE);
    return HOST_CHECK_DONE();
}
