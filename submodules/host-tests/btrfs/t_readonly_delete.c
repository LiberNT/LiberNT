/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Delete-pending on a read-only file fails unless the documented ignore flag is given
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

/* Read-only is the attribute that says the file stays: deleting it through the plain disposition fails with
   STATUS_CANNOT_DELETE, and FILE_DISPOSITION_IGNORE_READONLY_ATTRIBUTE is the documented way to override that */
static NTSTATUS SetDispositionEx(ULONG Flags)
{
    static DEVICE_OBJECT Device;
    static FILE_OBJECT FileObject;
    static WCHAR Path[] = L"\\dir\\file.txt";
    FILE_DISPOSITION_INFORMATION_EX DispositionEx;
    PIO_STACK_LOCATION Stack;
    PIRP Irp;

    RtlZeroMemory(&Vcb, sizeof(Vcb));
    RtlZeroMemory(&Fcb, sizeof(Fcb));
    /* Reuse the same CCB so cancellation must clear a previous override. */
    RtlZeroMemory(&FileObject, sizeof(FileObject));
    RtlZeroMemory(&DispositionEx, sizeof(DispositionEx));
    ExInitializeResourceLite(&Vcb.Resource);
    ExInitializeResourceLite(&Fcb.MainResource);
    Vcb.Writable = TRUE;
    Fcb.Signature = BTRFS_FCB_SIGNATURE;
    Fcb.Vcb = &Vcb;
    Fcb.Attributes = FILE_ATTRIBUTE_READONLY | FILE_ATTRIBUTE_ARCHIVE;
    Ccb.Signature = BTRFS_CCB_SIGNATURE;
    Ccb.ParentInode = 256;
    RtlInitUnicodeString(&Ccb.FullName, Path);
    Device.DeviceExtension = &Vcb;
    FileObject.DeviceObject = &Device;
    FileObject.FsContext = &Fcb;
    FileObject.FsContext2 = &Ccb;
    FileObject.SectionObjectPointer = &Fcb.SectionObjectPointers;
    DispositionEx.Flags = Flags;
    Irp = IoAllocateIrp(1, FALSE);
    IoSetNextIrpStackLocation(Irp);
    Stack = IoGetCurrentIrpStackLocation(Irp);
    Stack->FileObject = &FileObject;
    Stack->Parameters.SetFile.FileInformationClass = FileDispositionInformationEx;
    Stack->Parameters.SetFile.Length = sizeof(DispositionEx);
    Irp->AssociatedIrp.SystemBuffer = &DispositionEx;

    {
        NTSTATUS Status = BtrfsDispatchSetInformation(&Device, Irp);

        IoFreeIrp(Irp);
        return Status;
    }
}

int main(void)
{
    NTSTATUS Status;

    Status = SetDispositionEx(FILE_DISPOSITION_DELETE);
    HOST_CHECK_MSG(Status == STATUS_CANNOT_DELETE && !Fcb.DeletePending, "plain delete of read-only returned 0x%08X", (unsigned)Status);

    Status = SetDispositionEx(FILE_DISPOSITION_DELETE | FILE_DISPOSITION_IGNORE_READONLY_ATTRIBUTE);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS && Fcb.DeletePending, "ignore-flag delete of read-only returned 0x%08X", (unsigned)Status);
    if (Fcb.LinkName.Buffer) ExFreePoolWithTag(Fcb.LinkName.Buffer, TAG_BTRFS);
    Status = SetDispositionEx(FILE_DISPOSITION_DELETE | FILE_DISPOSITION_ON_CLOSE);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS && Ccb.DeleteOnClose && !Ccb.IgnoreReadOnlyOnClose,
                   "plain deferred disposition acquired an override");

    Status = SetDispositionEx(FILE_DISPOSITION_DELETE | FILE_DISPOSITION_ON_CLOSE |
                              FILE_DISPOSITION_IGNORE_READONLY_ATTRIBUTE);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS && Ccb.DeleteOnClose && Ccb.IgnoreReadOnlyOnClose && !Fcb.DeletePending,
                   "deferred disposition lost its override or ran immediately");

    Status = SetDispositionEx(FILE_DISPOSITION_ON_CLOSE | FILE_DISPOSITION_IGNORE_READONLY_ATTRIBUTE);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS && !Ccb.DeleteOnClose && !Ccb.IgnoreReadOnlyOnClose,
                   "cancelled disposition retained an override");
    return HOST_CHECK_DONE();
}
