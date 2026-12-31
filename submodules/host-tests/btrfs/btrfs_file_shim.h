/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     One Btrfs file with its inode on the disk and its data in the cache
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include "drivers/filesystems/btrfs/btrfsp.h"
#define BtrfsLinkEntry RealLinkEntry
#define BtrfsUnlinkEntry RealUnlinkEntry
#define BtrfsDeleteLink RealDeleteLink
#include "drivers/filesystems/btrfs/modify.c"
#undef BtrfsLinkEntry
#undef BtrfsUnlinkEntry
#undef BtrfsDeleteLink
#include "drivers/filesystems/btrfs/reserve.c"
#include "drivers/filesystems/btrfs/write.c"
#include "drivers/filesystems/btrfs/fileinfo.c"
#include "drivers/filesystems/btrfs/close.c"
#include <hostrt.h>

#define FILE_INODE 300
#define OTHER_INODE 301
#define SECTOR 4096
#define Disk Inodes[0]

BTRFS_GLOBAL BtrfsGlobal;
static BTRFS_VCB Vcb;
static BTRFS_FCB File;
static BTRFS_LIVE_ROOT Live;
static DEVICE_OBJECT Device;
static BTRFS_INODE_ITEM Inodes[2];
static ULONG Dirty;
static VOID (*TreeReleased)(VOID);

BOOLEAN BtrfsIsFsDevice(PDEVICE_OBJECT DeviceObject) { return FALSE; }
NTSTATUS BtrfsCompleteRequest(PIRP Irp, NTSTATUS Status, ULONG_PTR Information)
{
    Irp->IoStatus.Status = Status;
    Irp->IoStatus.Information = Information;
    return Status;
}

VOID BtrfsAcquireTreeShared(PBTRFS_VCB Volume) { ExAcquireResourceSharedLite(&Volume->TreeLock, TRUE); }
VOID BtrfsAcquireTreeExclusive(PBTRFS_VCB Volume) { ExAcquireResourceExclusiveLite(&Volume->TreeLock, TRUE); }
VOID BtrfsReleaseTree(PBTRFS_VCB Volume)
{
    VOID (*Routine)(VOID) = TreeReleased;

    ExReleaseResourceLite(&Volume->TreeLock);
    TreeReleased = NULL;
    if (Routine)
        Routine();
}

NTSTATUS BtrfsStartTransaction(PBTRFS_VCB Volume)
{
    HOST_CHECK(ExIsResourceAcquiredExclusiveLite(&Volume->TreeLock));
    return STATUS_SUCCESS;
}

NTSTATUS BtrfsFinishChange(PBTRFS_VCB Volume, NTSTATUS Status, ULONG Sequence) { return Status; }
NTSTATUS BtrfsReserveSpace(PBTRFS_VCB Volume, ULONGLONG Want, ULONGLONG Bytes) { return STATUS_SUCCESS; }
PBTRFS_LIVE_ROOT BtrfsLiveRoot(PBTRFS_VCB Volume, ULONGLONG Id) { return &Live; }

/* The inode is the only item that is kept; the extents of the file are not looked at */
NTSTATUS BtrfsLoadInode(PBTRFS_VCB Volume, const BTRFS_ROOT *Root, ULONGLONG Inode, PBTRFS_INODE_ITEM Item)
{
    HOST_CHECK(Inode == FILE_INODE || Inode == OTHER_INODE);
    *Item = Inodes[Inode - FILE_INODE];
    return STATUS_SUCCESS;
}

NTSTATUS BtrfsUpdateItem(PBTRFS_VCB Volume, PBTRFS_LIVE_ROOT Root, const BTRFS_KEY *Key, const VOID *Data, ULONG Size)
{
    HOST_CHECK((Key->ObjectId == FILE_INODE || Key->ObjectId == OTHER_INODE) && Key->Type == BTRFS_INODE_ITEM_KEY &&
               Size == sizeof(Disk));
    RtlCopyMemory(&Inodes[Key->ObjectId - FILE_INODE], Data, Size);
    return STATUS_SUCCESS;
}

/* The names of the file are only counted */
NTSTATUS BtrfsLinkEntry(PBTRFS_VCB Volume, const BTRFS_ROOT *Root, ULONGLONG Directory, PCUNICODE_STRING Name, ULONGLONG Inode, UCHAR Type)
{
    return STATUS_SUCCESS;
}

NTSTATUS BtrfsUnlinkEntry(PBTRFS_VCB Volume, const BTRFS_ROOT *Root, ULONGLONG Directory, PCUNICODE_STRING Name, ULONGLONG Inode)
{
    return STATUS_SUCCESS;
}

NTSTATUS BtrfsDeleteLink(PBTRFS_VCB Volume, const BTRFS_ROOT *Root, ULONGLONG Directory, PCUNICODE_STRING Name,
                         ULONGLONG Inode, PBTRFS_INODE_ITEM Item)
{
    HOST_CHECK(Item->LinkCount != 0);
    Item->LinkCount--;
    Item->ChangeTime = BtrfsNow();
    return BtrfsWriteInode(Volume, Root, Inode, Item);
}

VOID BtrfsReferenceFcb(PBTRFS_FCB Fcb) { Fcb->References++; }
VOID BtrfsDereferenceFcb(PBTRFS_FCB Fcb) { Fcb->References--; }
ULONG BtrfsInodeAttributes(const BTRFS_INODE_ITEM *Item, PCUNICODE_STRING Name, PULONG ReparseTag) { return FILE_ATTRIBUTE_ARCHIVE; }

NTSTATUS BtrfsSearch(PBTRFS_VCB Volume, const BTRFS_ROOT *Root, const BTRFS_KEY *Key, PBTRFS_PATH Path) { return STATUS_NOT_FOUND; }
NTSTATUS BtrfsPreviousItem(PBTRFS_VCB Volume, PBTRFS_PATH Path) { return STATUS_NO_MORE_ENTRIES; }
VOID BtrfsReleasePath(PBTRFS_VCB Volume, PBTRFS_PATH Path) { }
NTSTATUS BtrfsReadFileData(PBTRFS_FCB Fcb, ULONGLONG Offset, PUCHAR Buffer, ULONG Length)
{
    RtlZeroMemory(Buffer, Length);
    return STATUS_SUCCESS;
}

NTSTATUS BtrfsAllocate(PBTRFS_VCB Volume, ULONGLONG Want, ULONGLONG Length, PULONGLONG Logical)
{
    *Logical = 0x100000;
    return STATUS_SUCCESS;
}

NTSTATUS BtrfsWriteLogical(PBTRFS_VCB Volume, ULONGLONG Logical, const VOID *Buffer, ULONG Length) { return STATUS_SUCCESS; }
NTSTATUS BtrfsInsertChecksums(PBTRFS_VCB Volume, ULONGLONG Logical, const UCHAR *Data, ULONG Length) { return STATUS_SUCCESS; }
NTSTATUS BtrfsInsertItem(PBTRFS_VCB Volume, PBTRFS_LIVE_ROOT Root, const BTRFS_KEY *Key, const VOID *Data, ULONG Size, PVOID *Written)
{
    return STATUS_SUCCESS;
}

NTSTATUS BtrfsQueueRef(PBTRFS_VCB Volume, UCHAR Type, ULONGLONG ByteNr, ULONGLONG Length, ULONGLONG Root, ULONGLONG ObjectId, ULONGLONG Offset)
{
    return STATUS_SUCCESS;
}

BOOLEAN NTAPI FsRtlCheckLockForWriteAccess(PFILE_LOCK FileLock, PIRP Irp) { return TRUE; }
NTSTATUS NTAPI FsRtlFastUnlockAll(PFILE_LOCK FileLock, PFILE_OBJECT FileObject, PEPROCESS Process, PVOID Context) { return STATUS_SUCCESS; }
PEPROCESS NTAPI IoGetRequestorProcess(PIRP Irp) { return NULL; }
VOID NTAPI IoRemoveShareAccess(PFILE_OBJECT FileObject, PSHARE_ACCESS ShareAccess) { }
VOID NTAPI FsRtlNotifyFullReportChange(PNOTIFY_SYNC NotifySync, PLIST_ENTRY NotifyList, PSTRING FullTargetName,
                                       USHORT TargetNameOffset, PSTRING StreamName, PSTRING NormalizedParentName,
                                       ULONG FilterMatch, ULONG Action, PVOID TargetContext) { }
BOOLEAN NTAPI MmCanFileBeTruncated(PSECTION_OBJECT_POINTERS SectionPointer, PLARGE_INTEGER NewFileSize) { return TRUE; }
BOOLEAN NTAPI MmFlushImageSection(PSECTION_OBJECT_POINTERS SectionPointer, MMFLUSH_TYPE FlushType) { return TRUE; }

/* The cache holds the first Dirty bytes of the file */
VOID NTAPI CcInitializeCacheMap(PFILE_OBJECT FileObject, PCC_FILE_SIZES FileSizes, BOOLEAN PinAccess,
                                PCACHE_MANAGER_CALLBACKS Callbacks, PVOID LazyWriteContext) { }
VOID NTAPI CcSetFileSizes(PFILE_OBJECT FileObject, PCC_FILE_SIZES FileSizes)
{
    HOST_CHECK(FileObject->SectionObjectPointer == &File.SectionObjectPointers);
    Dirty = (ULONG)min(Dirty, FileSizes->FileSize.QuadPart);
}

BOOLEAN NTAPI CcCopyWrite(PFILE_OBJECT FileObject, PLARGE_INTEGER FileOffset, ULONG Length, BOOLEAN Wait, PVOID Buffer)
{
    Dirty = max(Dirty, FileOffset->LowPart + Length);
    return TRUE;
}

BOOLEAN NTAPI CcPurgeCacheSection(PSECTION_OBJECT_POINTERS SectionObjectPointer, PLARGE_INTEGER FileOffset, ULONG Length, ULONG Flags)
{
    Dirty = 0;
    return TRUE;
}

BOOLEAN NTAPI CcUninitializeCacheMap(PFILE_OBJECT FileObject, PLARGE_INTEGER TruncateSize, PCACHE_UNINITIALIZE_EVENT Event)
{
    if (TruncateSize)
        Dirty = min(Dirty, TruncateSize->LowPart);
    return TRUE;
}

static VOID OpenFcb(PBTRFS_FCB Fcb, PFILE_OBJECT FileObject, PBTRFS_CCB Ccb)
{
    static WCHAR Name[] = L"\\a.txt";

    RtlZeroMemory(FileObject, sizeof(*FileObject));
    RtlZeroMemory(Ccb, sizeof(*Ccb));
    Ccb->Signature = BTRFS_CCB_SIGNATURE;
    Ccb->ParentInode = 256;
    RtlInitUnicodeString(&Ccb->FullName, Name);
    InsertTailList(&Fcb->OpenFiles, &Ccb->OpenEntry);
    FileObject->DeviceObject = &Device;
    FileObject->FsContext = Fcb;
    FileObject->FsContext2 = Ccb;
    FileObject->SectionObjectPointer = &Fcb->SectionObjectPointers;
    Fcb->OpenHandles++;
    Vcb.OpenHandles++;
}

static VOID MakeFile(ULONG LinkCount)
{
    static VPB Vpb;

    RtlZeroMemory(&Vcb, sizeof(Vcb));
    RtlZeroMemory(&File, sizeof(File));
    RtlZeroMemory(Inodes, sizeof(Inodes));
    ExInitializeResourceLite(&Vcb.Resource);
    ExInitializeResourceLite(&Vcb.TreeLock);
    ExInitializeResourceLite(&File.MainResource);
    ExInitializeResourceLite(&File.PagingIoResource);
    ExInitializeFastMutex(&File.ExtentCacheLock);
    InitializeListHead(&File.OpenFiles);
    InitializeListHead(&Vcb.FcbList);
    InsertTailList(&Vcb.FcbList, &File.VcbLinks);
    Device.DeviceExtension = &Vcb;
    Vcb.Vpb = &Vpb;
    Vcb.Writable = TRUE;
    Vcb.SectorSize = SECTOR;
    Vcb.DeviceSectorSize = 512;
    Vcb.TransId = 7;
    Disk.Mode = BTRFS_S_IFREG | 0644;
    Disk.LinkCount = LinkCount;
    File.Signature = BTRFS_FCB_SIGNATURE;
    File.Vcb = &Vcb;
    File.Inode = FILE_INODE;
    File.InodeItem = Disk;
    Dirty = 0;
    TreeReleased = NULL;
}

static NTSTATUS Send(PDRIVER_DISPATCH Dispatch, PFILE_OBJECT FileObject, ULONG Flags, IO_STACK_LOCATION *Parameters, PVOID Buffer)
{
    PIRP Irp = IoAllocateIrp(1, FALSE);
    PIO_STACK_LOCATION Stack;
    NTSTATUS Status;
    MDL Mdl = { 0 };

    IoSetNextIrpStackLocation(Irp);
    Stack = IoGetCurrentIrpStackLocation(Irp);
    if (Parameters)
        Stack->Parameters = Parameters->Parameters;
    Stack->FileObject = FileObject;
    Irp->Flags = Flags;
    Irp->UserBuffer = Buffer;
    Irp->AssociatedIrp.SystemBuffer = Buffer;
    if (Flags & IRP_PAGING_IO)
    {
        Mdl.MdlFlags = MDL_MAPPED_TO_SYSTEM_VA;
        Mdl.MappedSystemVa = Buffer;
        Irp->MdlAddress = &Mdl;
    }
    Status = Dispatch(&Device, Irp);
    Irp->MdlAddress = NULL;
    Irp->UserBuffer = Irp->AssociatedIrp.SystemBuffer = NULL;
    IoFreeIrp(Irp);
    return Status;
}

static NTSTATUS Write(PFILE_OBJECT FileObject, ULONG Flags, ULONG Offset, ULONG Length)
{
    static UCHAR Data[4 * SECTOR];
    IO_STACK_LOCATION Stack = { 0 };

    Stack.Parameters.Write.ByteOffset.QuadPart = Offset;
    Stack.Parameters.Write.Length = Length;
    return Send(BtrfsDispatchWrite, FileObject, Flags, &Stack, Data);
}

/* The lazy writer brings what the cache holds to the disk */
static VOID LazyWrite(PFILE_OBJECT FileObject)
{
    ULONG Length = ALIGN_UP_BY(Dirty, SECTOR);

    Dirty = 0;
    if (Length)
        HOST_CHECK(Write(FileObject, IRP_PAGING_IO | IRP_NOCACHE, 0, Length) == STATUS_SUCCESS);
}

static NTSTATUS SetInformation(PFILE_OBJECT FileObject, FILE_INFORMATION_CLASS Class, PVOID Buffer, ULONG Length)
{
    IO_STACK_LOCATION Stack = { 0 };

    Stack.Parameters.SetFile.FileInformationClass = Class;
    Stack.Parameters.SetFile.Length = Length;
    return Send(BtrfsDispatchSetInformation, FileObject, 0, &Stack, Buffer);
}

static NTSTATUS GiveName(PFILE_OBJECT FileObject, FILE_INFORMATION_CLASS Class, PCWSTR Name)
{
    ULONG Length = (ULONG)(wcslen(Name) * sizeof(WCHAR));
    union
    {
        FILE_RENAME_INFORMATION Info;
        UCHAR Space[sizeof(FILE_RENAME_INFORMATION) + 64];
    } Buffer = { 0 };
    IO_STACK_LOCATION Stack = { 0 };

    Buffer.Info.FileNameLength = Length;
    RtlCopyMemory(Buffer.Info.FileName, Name, Length);
    Stack.Parameters.SetFile.FileInformationClass = Class;
    Stack.Parameters.SetFile.Length = sizeof(Buffer);
    Stack.Parameters.SetFile.ReplaceIfExists = TRUE;
    return Send(BtrfsDispatchSetInformation, FileObject, 0, &Stack, &Buffer);
}
