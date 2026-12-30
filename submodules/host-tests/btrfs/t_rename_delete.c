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

/* Two opens of one link follow the rename. Neither a second name in
 * the same directory nor the same name in another directory may move. */
static VOID DispositionKeepsTrackedLink(VOID)
{
    static DEVICE_OBJECT Device;
    static FILE_OBJECT FileObject;
    BTRFS_CCB Source = { 0 }, Alias = { 0 }, DifferentParent = { 0 };
    UNICODE_STRING Directory, Leaf, OldName, NewPath;
    PBTRFS_RENAME_NAME Storage;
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
    Fcb.InodeItem.LinkCount = 3;
    Ccb.Signature = BTRFS_CCB_SIGNATURE;
    Ccb.ParentInode = Source.ParentInode = Alias.ParentInode = 256;
    DifferentParent.ParentInode = 257;
    RtlInitUnicodeString(&Ccb.FullName, L"\\dir\\original.txt");
    Source.FullName = Ccb.FullName;
    RtlInitUnicodeString(&Alias.FullName, L"\\dir\\alias.txt");
    RtlInitUnicodeString(&DifferentParent.FullName, L"\\other\\original.txt");
    InitializeListHead(&Fcb.OpenFiles);
    InsertTailList(&Fcb.OpenFiles, &Source.OpenEntry);
    InsertTailList(&Fcb.OpenFiles, &Ccb.OpenEntry);
    InsertTailList(&Fcb.OpenFiles, &Alias.OpenEntry);
    InsertTailList(&Fcb.OpenFiles, &DifferentParent.OpenEntry);
    RtlInitUnicodeString(&Directory, L"\\dest");
    RtlInitUnicodeString(&Leaf, L"renamed.txt");
    Status = BtrfsBuildName(&Directory, &Leaf, &NewPath, &Storage);
    HOST_CHECK_MSG(NT_SUCCESS(Status), "name allocation failed");
    if (!NT_SUCCESS(Status)) return;
    BtrfsLastComponent(&Source.FullName, &OldName);
    BtrfsRenamePeers(&Fcb, &Source, &OldName, 300, &NewPath, Storage);
    HOST_CHECK_MSG(Ccb.ParentInode == 300 && Storage->References == 2,
                   "rename did not update both opens");
    HOST_CHECK_MSG(Alias.ParentInode == 256 && DifferentParent.ParentInode == 257 &&
                   !Alias.AllocatedName && !DifferentParent.AllocatedName, "an unrelated link moved");
    BtrfsReleaseRenameName(Storage);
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
    HOST_CHECK_MSG(Fcb.ParentInode == 300 && RtlEqualUnicodeString(&Fcb.LinkName, &Leaf, FALSE),
                   "disposition used a stale path");
    BtrfsReleaseRenameName(Ccb.AllocatedName);
    HOST_CHECK_MSG(!Vcb.Resource.ActiveCount && !Fcb.MainResource.ActiveCount, "a resource is left held");

    ExFreePoolWithTag(Fcb.LinkName.Buffer, TAG_BTRFS);
    Fcb.LinkName.Buffer = NULL;
    IoFreeIrp(Irp);
}

int main(void)
{
    DispositionKeepsTrackedLink();
    return HOST_CHECK_DONE();
}
