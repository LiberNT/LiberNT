/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Delete-pending through one handle must not regress the link a rename through another handle moved
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/filesystems/btrfs/btrfsp.h"
#include "drivers/filesystems/btrfs/fileinfo.c"
#include <hostrt.h>

BOOLEAN BtrfsIsFsDevice(PDEVICE_OBJECT DeviceObject)
{
    return FALSE;
}

NTSTATUS BtrfsCompleteRequest(PIRP Irp, NTSTATUS Status, ULONG_PTR Information)
{
    return Status;
}

BOOLEAN NTAPI MmFlushImageSection(PSECTION_OBJECT_POINTERS SectionPointer, MMFLUSH_TYPE FlushType)
{
    return TRUE;
}

static BTRFS_VCB Vcb;
static BTRFS_FCB Fcb;
static BTRFS_CCB Ccb;

/* After a rename through another handle, the tree indexes the file as "\dir\renamed.txt" and the FCB tracks that
   link, while this handle still carries its open-time path "\dir\original.txt". Marking the file delete-pending
   through this handle must keep the tracked link: the close-time delete resolves the file through it, and the
   stale open-time name is a tree lookup miss that aborts the transaction. */
static VOID DispositionKeepsTrackedLink(VOID)
{
    static DEVICE_OBJECT Device;
    static FILE_OBJECT FileObject;
    static WCHAR TrackedName[] = L"renamed.txt";
    static WCHAR StalePath[] = L"\\dir\\original.txt";
    FILE_DISPOSITION_INFORMATION Disposition = { TRUE };
    PIO_STACK_LOCATION Stack;
    NTSTATUS Status;
    PIRP Irp;

    RtlZeroMemory(&Vcb, sizeof(Vcb));
    RtlZeroMemory(&Fcb, sizeof(Fcb));
    RtlZeroMemory(&Ccb, sizeof(Ccb));
    RtlZeroMemory(&FileObject, sizeof(FileObject));
    ExInitializeResourceLite(&Vcb.Resource);
    ExInitializeResourceLite(&Fcb.MainResource);
    Vcb.Writable = TRUE;
    Fcb.Signature = BTRFS_FCB_SIGNATURE;
    Fcb.Vcb = &Vcb;
    Fcb.LinkName.Buffer = ExAllocatePoolUninitialized(PagedPool, sizeof(TrackedName), TAG_BTRFS);
    RtlCopyMemory(Fcb.LinkName.Buffer, TrackedName, sizeof(TrackedName));
    Fcb.LinkName.Length = sizeof(TrackedName) - sizeof(WCHAR);
    Fcb.LinkName.MaximumLength = sizeof(TrackedName);
    Fcb.ParentInode = 300;
    Ccb.Signature = BTRFS_CCB_SIGNATURE;
    Ccb.ParentInode = 256;
    RtlInitUnicodeString(&Ccb.FullName, StalePath);
    Device.DeviceExtension = &Vcb;
    FileObject.DeviceObject = &Device;
    FileObject.FsContext = &Fcb;
    FileObject.FsContext2 = &Ccb;
    FileObject.SectionObjectPointer = &Fcb.SectionObjectPointers;
    Irp = IoAllocateIrp(1, FALSE);
    IoSetNextIrpStackLocation(Irp);
    Stack = IoGetCurrentIrpStackLocation(Irp);
    Stack->FileObject = &FileObject;
    Stack->Parameters.SetFile.FileInformationClass = FileDispositionInformation;
    Stack->Parameters.SetFile.Length = sizeof(Disposition);
    Irp->AssociatedIrp.SystemBuffer = &Disposition;

    Status = BtrfsDispatchSetInformation(&Device, Irp);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS && Fcb.DeletePending, "disposition returned 0x%08X", (unsigned)Status);
    HOST_CHECK_MSG(Fcb.ParentInode == 300 && Fcb.LinkName.Length == sizeof(TrackedName) - sizeof(WCHAR) &&
                   RtlCompareMemory(Fcb.LinkName.Buffer, TrackedName, Fcb.LinkName.Length) == Fcb.LinkName.Length,
                   "disposition regressed the tracked link to the handle's stale open-time path");
    HOST_CHECK_MSG(!Vcb.Resource.ActiveCount && !Fcb.MainResource.ActiveCount, "a resource is left held");

    ExFreePoolWithTag(Fcb.LinkName.Buffer, TAG_BTRFS);
    IoFreeIrp(Irp);
}

int main(void)
{
    DispositionKeepsTrackedLink();
    return HOST_CHECK_DONE();
}
