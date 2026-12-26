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

/* A rename moves both opens of the same entry, but neither alias. */
static VOID RenameThenDelete(VOID)
{
    static EXT4_FCB Fcb;
    static EXT4_CCB Ccb, Source, Alias, OtherParent;
    UNICODE_STRING Root = RTL_CONSTANT_STRING(L"\\");
    UNICODE_STRING Leaf = RTL_CONSTANT_STRING(L"t10renamed");
    UNICODE_STRING FullName;
    PEXT4_RENAME_NAME Storage;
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
    Source = Alias = OtherParent = Ccb;
    Alias.Name[0] = 'x';
    OtherParent.ParentInode = 3;
    InitializeListHead(&Fcb.OpenFiles);
    InsertTailList(&Fcb.OpenFiles, &Source.OpenEntry);
    InsertTailList(&Fcb.OpenFiles, &Ccb.OpenEntry);
    InsertTailList(&Fcb.OpenFiles, &Alias.OpenEntry);
    InsertTailList(&Fcb.OpenFiles, &OtherParent.OpenEntry);
    Status = Ext4BuildName(&Root, &Leaf, &FullName, &Storage);
    HOST_CHECK_MSG(NT_SUCCESS(Status), "rename allocation failed");
    if (!NT_SUCCESS(Status)) return;
    Ext4RenamePeers(&Fcb, &Source, 4, "t10renamed", 10, &FullName, Storage);
    HOST_CHECK_MSG(Storage->References == 2 && Ccb.AllocatedName == Storage, "peer did not retain the name");
    HOST_CHECK_MSG(!Alias.AllocatedName && !OtherParent.AllocatedName, "rename changed another link");
    RemoveEntryList(&Source.OpenEntry);
    RemoveEntryList(&Alias.OpenEntry);
    RemoveEntryList(&OtherParent.OpenEntry);
    Ext4ReleaseRenameName(Storage);
    HOST_CHECK_MSG(RtlEqualUnicodeString(&Ccb.FullName, &FullName, FALSE), "peer lost the shared path");

    Fcb.OpenHandles = 1;
    Vcb.OpenHandles = 1;
    Device.DeviceExtension = &Vcb;
    FileObject.DeviceObject = &Device;
    FileObject.FsContext = &Fcb;
    FileObject.FsContext2 = &Ccb;
    FileObject.SectionObjectPointer = &Fcb.SectionObjectPointers;

    /* Request deletion through the second handle. */
    Irp = IoAllocateIrp(1, FALSE);
    IoSetNextIrpStackLocation(Irp);
    Stack = IoGetCurrentIrpStackLocation(Irp);
    Stack->FileObject = &FileObject;
    Stack->Parameters.SetFile.FileInformationClass = FileDispositionInformation;
    Stack->Parameters.SetFile.Length = sizeof(Disposition);
    Irp->AssociatedIrp.SystemBuffer = &Disposition;
    Status = Ext4DispatchSetInformation(&Device, Irp);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS && Fcb.DeletePending, "delete-pend returns 0x%08X", (unsigned)Status);

    IoFreeIrp(Irp);
    Irp = IoAllocateIrp(1, FALSE);
    IoSetNextIrpStackLocation(Irp);
    Stack = IoGetCurrentIrpStackLocation(Irp);
    Stack->FileObject = &FileObject;
    Status = Ext4DispatchCleanup(&Device, Irp);
    IoFreeIrp(Irp);
    HOST_CHECK_MSG(NT_SUCCESS(Status) && IsListEmpty(&Fcb.OpenFiles), "cleanup left a linked handle");
    Ext4ReleaseRenameName(Ccb.AllocatedName);
    HOST_CHECK_MSG(Unlinks == 1 && UnlinkedParent == 4, "unexpected unlink count %u or parent %u", Unlinks, UnlinkedParent);
    HOST_CHECK_MSG(UnlinkedLength == 10 && RtlCompareMemory(UnlinkedName, "t10renamed", 10) == 10,
                   "the unlinked name is the current link, not the stale open-time one (%.*s)",
                   (int)UnlinkedLength, UnlinkedName);
}

static VOID DeleteFirstLink(BOOLEAN Posix)
{
    static EXT4_FCB Fcb;
    static EXT4_CCB First, Second;
    FILE_OBJECT FileObject = {0};
    NTSTATUS Status;

    Setup(&Fcb, &First);
    First.ParentInode = 2;
    First.NameLength = 5;
    RtlCopyMemory(First.Name, "first", 5);
    Second = First;
    Second.NameLength = 6;
    RtlCopyMemory(Second.Name, "second", 6);
    InitializeListHead(&Fcb.OpenFiles);
    InsertTailList(&Fcb.OpenFiles, &First.OpenEntry);
    InsertTailList(&Fcb.OpenFiles, &Second.OpenEntry);
    ExAcquireResourceExclusiveLite(&Vcb.Resource, TRUE);
    ExAcquireResourceExclusiveLite(&Fcb.MainResource, TRUE);
    if (Posix)
    {
        Status = Ext4PosixDelete(&Fcb, &First);
        HOST_CHECK_MSG(NT_SUCCESS(Status) && UnlinkedParent == 2 && UnlinkedLength == 5 &&
                       RtlCompareMemory(UnlinkedName, "first", 5) == 5, "POSIX unlink selected the other hard link");
    }
    else
    {
        Status = Ext4MarkDeletePending(&Fcb, &First, &FileObject, TRUE, FALSE);
        HOST_CHECK_MSG(NT_SUCCESS(Status) && Fcb.DeleteParent == 2 && Fcb.DeleteNameLength == 5 &&
                       RtlCompareMemory(Fcb.DeleteName, "first", 5) == 5, "pending delete selected the other hard link");
    }
    ExReleaseResourceLite(&Fcb.MainResource);
    ExReleaseResourceLite(&Vcb.Resource);
}

int main(void)
{
    RenameThenDelete();
    DeleteFirstLink(FALSE);
    DeleteFirstLink(TRUE);
    return HOST_CHECK_DONE();
}
