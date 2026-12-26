/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/gpl-2.0-or-later)
 * PURPOSE:     A delete pending through a handle opened before a rename removes the link the file
 *              is reachable by, not the stale open-time name of the requesting handle
 * COPYRIGHT:   Copyright 2026 LiberNT
 */
#include "drivers/filesystems/ext4/ext4p.h"
#include "drivers/filesystems/ext4/fcb.c"
#include "drivers/filesystems/ext4/fileinfo.c"
#include "drivers/filesystems/ext4/write.c"
#include "drivers/filesystems/ext4/close.c"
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

BOOLEAN NTAPI CcUninitializeCacheMap(PFILE_OBJECT FileObject, PLARGE_INTEGER TruncateSize,
                                     PCACHE_UNINITIALIZE_EVENT UninitializeCompleteEvent)
{
    return TRUE;
}

VOID NTAPI FsRtlNotifyCleanup(IN PNOTIFY_SYNC NotifySync, IN PLIST_ENTRY NotifyList, IN PVOID FsContext)
{
}

NTSTATUS NTAPI FsRtlFastUnlockAll(IN PFILE_LOCK FileLock, IN PFILE_OBJECT FileObject, IN PEPROCESS Process,
                                 IN PVOID Context)
{
    return STATUS_SUCCESS;
}

PEPROCESS NTAPI IoGetRequestorProcess(IN PIRP Irp)
{
    return NULL;
}

VOID NTAPI IoRemoveShareAccess(IN PFILE_OBJECT FileObject, IN OUT PSHARE_ACCESS ShareAccess)
{
}

VOID Ext4LockCore(PEXT4_VCB Vcb)
{
}

VOID Ext4UnlockCore(PEXT4_VCB Vcb)
{
}

NTSTATUS Ext4Status(PEXT4_VCB Vcb, int Error)
{
    return Error == 0 ? STATUS_SUCCESS : STATUS_IO_DEVICE_ERROR;
}

VOID Ext4MarkCoreDirty(PEXT4_VCB Vcb)
{
}

VOID Ext4NotifyChange(PEXT4_VCB Vcb, PCUNICODE_STRING FullName, ULONG Filter, ULONG Action)
{
}

static EXT4_VCB Vcb;
static CHAR UnlinkedName[EXT4_NAME_BYTES];
static uint32_t UnlinkedLength, UnlinkedParent, Unlinks;

int E4Unlink(E4_VOLUME *Volume, uint32_t Directory, const char *Name, uint32_t NameLength, uint32_t Inode,
             bool *LastLink)
{
    UnlinkedParent = Directory;
    UnlinkedLength = NameLength;
    RtlCopyMemory(UnlinkedName, Name, NameLength);
    Unlinks++;
    *LastLink = true;
    return 0;
}

static VOID Setup(PEXT4_FCB Fcb, PEXT4_CCB Ccb)
{
    RtlZeroMemory(&Vcb, sizeof(Vcb));
    RtlZeroMemory(Fcb, sizeof(*Fcb));
    RtlZeroMemory(Ccb, sizeof(*Ccb));
    ExInitializeResourceLite(&Vcb.Resource);
    ExInitializeResourceLite(&Fcb->MainResource);
    ExInitializeResourceLite(&Fcb->PagingIoResource);
    Vcb.Writable = TRUE;
    InitializeListHead(&Vcb.DirNotifyList);
    Fcb->Signature = EXT4_FCB_SIGNATURE;
    Fcb->Vcb = &Vcb;
    Fcb->Inode = 42;
    Fcb->Attr.Mode = E4_S_IFREG | 0644;
    Ccb->Signature = EXT4_CCB_SIGNATURE;
    Unlinks = 0;
    UnlinkedLength = 0;
}

/* T10: the handle still carries the open-time name after the rename; the close-time delete
   must unlink the name the file is reachable by */
static VOID RenameThenDelete(VOID)
{
    static EXT4_FCB Fcb;
    static EXT4_CCB Ccb;
    static DEVICE_OBJECT Device;
    static FILE_OBJECT FileObject;
    PIO_STACK_LOCATION Stack;
    NTSTATUS Status;
    PIRP Irp;
    FILE_DISPOSITION_INFORMATION Disposition = { TRUE };

    Setup(&Fcb, &Ccb);
    /* the file was renamed to "t10renamed" after this handle was opened as "t10original" */
    Ccb.ParentInode = 2;
    Ccb.NameLength = 11;
    RtlCopyMemory(Ccb.Name, "t10original", 11);
    Fcb.LinkParent = 2;
    Fcb.LinkNameLength = 10;
    RtlCopyMemory(Fcb.LinkName, "t10renamed", 10);
    Fcb.OpenHandles = 1;
    Vcb.OpenHandles = 1;
    Device.DeviceExtension = &Vcb;
    FileObject.DeviceObject = &Device;
    FileObject.FsContext = &Fcb;
    FileObject.FsContext2 = &Ccb;
    FileObject.SectionObjectPointer = &Fcb.SectionObjectPointers;

    /* pend the delete through the stale handle */
    Irp = IoAllocateIrp(1, FALSE);
    IoSetNextIrpStackLocation(Irp);
    Stack = IoGetCurrentIrpStackLocation(Irp);
    Stack->FileObject = &FileObject;
    Stack->Parameters.SetFile.FileInformationClass = FileDispositionInformation;
    Stack->Parameters.SetFile.Length = sizeof(Disposition);
    Irp->AssociatedIrp.SystemBuffer = &Disposition;
    Status = Ext4DispatchSetInformation(&Device, Irp);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS && Fcb.DeletePending, "delete-pend returns 0x%08X", (unsigned)Status);

    /* the last close unlinks the name the file is reachable by, not the handle's stale one */
    Irp = IoAllocateIrp(1, FALSE);
    IoSetNextIrpStackLocation(Irp);
    Stack = IoGetCurrentIrpStackLocation(Irp);
    Stack->FileObject = &FileObject;
    Status = Ext4DispatchCleanup(&Device, Irp);
    HOST_CHECK_MSG(Unlinks == 1, "the close-time delete unlinks once, not %lu", Unlinks);
    HOST_CHECK_MSG(UnlinkedLength == 10 && RtlCompareMemory(UnlinkedName, "t10renamed", 10) == 10,
                   "the unlinked name is the current link, not the stale open-time one (%.*s)",
                   (int)UnlinkedLength, UnlinkedName);
}

int main(void)
{
    RenameThenDelete();
    return HOST_CHECK_DONE();
}
