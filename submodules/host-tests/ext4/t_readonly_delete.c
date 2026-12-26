/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Delete-pending on a read-only file fails with STATUS_CANNOT_DELETE unless the caller
 *              passes FILE_DISPOSITION_IGNORE_READONLY_ATTRIBUTE, as the NTFS driver enforces
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/filesystems/ext4/ext4p.h"
#include "drivers/filesystems/ext4/fcb.c"
#include "drivers/filesystems/ext4/fileinfo.c"
#include "drivers/filesystems/ext4/write.c"
#include <hostrt.h>

BOOLEAN Ext4IsFsDevice(PDEVICE_OBJECT DeviceObject)
{
    return FALSE;
}

NTSTATUS Ext4CompleteRequest(PIRP Irp, NTSTATUS Status, ULONG_PTR Information)
{
    return Status;
}

BOOLEAN NTAPI MmFlushImageSection(PSECTION_OBJECT_POINTERS SectionPointer, MMFLUSH_TYPE FlushType)
{
    return TRUE;
}

static EXT4_VCB Vcb;
static ULONG Unlinks;

NTSTATUS Ext4UnlinkName(PEXT4_FCB Fcb, ULONG ParentInode, const CHAR *Name, ULONG NameLength)
{
    Unlinks++;
    return STATUS_IO_DEVICE_ERROR;
}

static NTSTATUS Run(ULONG Flags)
{
    static DEVICE_OBJECT Device;
    static FILE_OBJECT FileObject;
    static WCHAR Name[] = L"\\rodfile";
    static EXT4_FCB Fcb;
    static EXT4_CCB Ccb;
    PIO_STACK_LOCATION Stack;
    NTSTATUS Status;
    PIRP Irp;
    FILE_DISPOSITION_INFORMATION_EX DispositionEx = { Flags };

    RtlZeroMemory(&Vcb, sizeof(Vcb));
    RtlZeroMemory(&Fcb, sizeof(Fcb));
    RtlZeroMemory(&Ccb, sizeof(Ccb));
    RtlZeroMemory(&FileObject, sizeof(FileObject));
    ExInitializeResourceLite(&Vcb.Resource);
    ExInitializeResourceLite(&Fcb.MainResource);
    Vcb.Writable = TRUE;
    Fcb.Signature = EXT4_FCB_SIGNATURE;
    Ccb.Signature = EXT4_CCB_SIGNATURE;
    Ccb.ParentInode = 2;
    Ccb.NameLength = 7;
    RtlCopyMemory(Ccb.Name, "rodfile", 7);
    Fcb.LinkParent = 2;
    Fcb.LinkNameLength = 7;
    RtlCopyMemory(Fcb.LinkName, "rodfile", 7);
    RtlInitUnicodeString(&Ccb.FullName, Name);
    Fcb.Vcb = &Vcb;
    /* a writable-mode file whose xattr records read-only: the xattr is what the attribute read reports */
    Fcb.Attr.Mode = E4_S_IFREG | 0644;
    Fcb.Attr.HasNtAttrs = TRUE;
    Fcb.Attr.NtAttrs = FILE_ATTRIBUTE_READONLY;
    Device.DeviceExtension = &Vcb;
    FileObject.DeviceObject = &Device;
    FileObject.FsContext = &Fcb;
    FileObject.FsContext2 = &Ccb;
    FileObject.SectionObjectPointer = &Fcb.SectionObjectPointers;
    Irp = IoAllocateIrp(1, FALSE);
    IoSetNextIrpStackLocation(Irp);
    Stack = IoGetCurrentIrpStackLocation(Irp);
    Stack->FileObject = &FileObject;
    Stack->Parameters.SetFile.FileInformationClass = FileDispositionInformationEx;
    Stack->Parameters.SetFile.Length = sizeof(DispositionEx);
    Irp->AssociatedIrp.SystemBuffer = &DispositionEx;

    Status = Ext4DispatchSetInformation(&Device, Irp);
    HOST_CHECK_MSG(!Vcb.Resource.ActiveCount && !Fcb.MainResource.ActiveCount, "disposition leaves a resource held");
    if (Flags & FILE_DISPOSITION_ON_CLOSE)
    {
        HOST_CHECK_MSG(NT_SUCCESS(Status) && Ccb.DeleteOnClose && Ccb.IgnoreReadOnlyOnClose, "deferred override lost");
        DispositionEx.Flags = FILE_DISPOSITION_ON_CLOSE;
        Status = Ext4DispatchSetInformation(&Device, Irp);
        HOST_CHECK_MSG(NT_SUCCESS(Status) && !Ccb.DeleteOnClose && !Ccb.IgnoreReadOnlyOnClose,
                       "cancelling delete retained the override");
        DispositionEx.Flags |= FILE_DISPOSITION_DELETE;
        Status = Ext4DispatchSetInformation(&Device, Irp);
        HOST_CHECK_MSG(NT_SUCCESS(Status) && Ccb.DeleteOnClose && !Ccb.IgnoreReadOnlyOnClose,
                       "plain delete inherited the override");
    }
    IoFreeIrp(Irp);
    return Status;
}

int main(void)
{
    E4_ATTR Attr = {0};
    NTSTATUS Status;

    Status = Run(FILE_DISPOSITION_DELETE);
    HOST_CHECK_MSG(Status == STATUS_CANNOT_DELETE, "plain delete-pending on a read-only file returned 0x%08X", (unsigned)Status);

    Status = Run(FILE_DISPOSITION_DELETE | FILE_DISPOSITION_IGNORE_READONLY_ATTRIBUTE);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "ignore-readonly delete-pending returned 0x%08X", (unsigned)Status);

    Status = Run(FILE_DISPOSITION_ON_CLOSE | FILE_DISPOSITION_DELETE | FILE_DISPOSITION_IGNORE_READONLY_ATTRIBUTE);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "deferred delete returned 0x%08X", (unsigned)Status);

    Status = Run(FILE_DISPOSITION_DELETE | FILE_DISPOSITION_POSIX_SEMANTICS);
    HOST_CHECK_MSG(Status == STATUS_CANNOT_DELETE && Unlinks == 0, "read-only POSIX delete reached unlink");
    Status = Run(FILE_DISPOSITION_DELETE | FILE_DISPOSITION_POSIX_SEMANTICS | FILE_DISPOSITION_IGNORE_READONLY_ATTRIBUTE);
    HOST_CHECK_MSG(Status == STATUS_IO_DEVICE_ERROR && Unlinks == 1, "POSIX override lost the unlink error");

    Attr.Mode = E4_S_IFREG | 0644;
    Attr.HasNtAttrs = TRUE;
    Attr.NtAttrs = FILE_ATTRIBUTE_HIDDEN;
    Attr.ArchiveCleared = true;
    HOST_CHECK_MSG(Ext4FileAttributes(&Attr, NULL, 0, NULL) == FILE_ATTRIBUTE_HIDDEN, "archive clear lost");
    Attr.ArchiveCleared = false;
    HOST_CHECK_MSG(Ext4FileAttributes(&Attr, NULL, 0, NULL) == (FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_ARCHIVE),
                   "stored attributes hide the archive bit after a write");
    Attr.Mode = E4_S_IFDIR | 0755;
    Attr.NtAttrs = FILE_ATTRIBUTE_ARCHIVE;
    HOST_CHECK_MSG(Ext4FileAttributes(&Attr, NULL, 0, NULL) == (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_ARCHIVE),
                   "directory archive bit lost");

    return HOST_CHECK_DONE();
}
