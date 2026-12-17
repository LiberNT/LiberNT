/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Lock and result of a FAT read posted to the stack overflow thread
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/filesystems/vfatfs/rw.c"
#include <hostrt.h>

#define READ_OFFSET 1024
#define READ_LENGTH 512
#define OLD_POSITION 77

typedef struct
{
    PCSTR Name;
    ULONG FcbFlags;
    ULONG IrpFlags;
    BOOLEAN Cached;
} READ_CASE;

static const READ_CASE Cases[] =
{
    { "volume", FCB_IS_VOLUME, IRP_NOCACHE, FALSE },
    { "cached", 0, 0, TRUE },
    { "non-cached", FCB_IS_FAT, IRP_NOCACHE, FALSE },
    { "paging", FCB_IS_FAT, IRP_PAGING_IO | IRP_NOCACHE, FALSE },
};

PVFAT_GLOBAL_DATA VfatGlobalData;
static VFAT_GLOBAL_DATA GlobalData;
static struct
{
    PFSRTL_STACK_OVERFLOW_ROUTINE Routine;
    PVOID Context;
    PKEVENT Event;
    BOOLEAN Paging;
} Post;
static PERESOURCE Lock;
static const READ_CASE *Case;
static NTSTATUS ReadResult;
static ULONG Posts, Reads;

static VOID NTAPI SavePost(PVOID Context, PKEVENT Event, PFSRTL_STACK_OVERFLOW_ROUTINE Routine, BOOLEAN Paging)
{
    Post.Routine = Routine;
    Post.Context = Context;
    Post.Event = Event;
    Post.Paging = Paging;
    Posts++;
}

VOID NTAPI FsRtlPostStackOverflow(PVOID Context, PKEVENT Event, PFSRTL_STACK_OVERFLOW_ROUTINE Routine)
{
    SavePost(Context, Event, Routine, FALSE);
}

VOID NTAPI FsRtlPostPagingFileStackOverflow(PVOID Context, PKEVENT Event, PFSRTL_STACK_OVERFLOW_ROUTINE Routine)
{
    SavePost(Context, Event, Routine, TRUE);
}

/* The overflow thread runs only once the caller waits for it */
NTSTATUS NTAPI KeWaitForSingleObject(PVOID Object, KWAIT_REASON Reason, KPROCESSOR_MODE Mode, BOOLEAN Alertable, PLARGE_INTEGER Timeout)
{
    PFSRTL_STACK_OVERFLOW_ROUTINE Routine = Post.Routine;

    HOST_CHECK_MSG(Routine && Object == Post.Event, "%s: a wait for something else than the posted read", Case->Name);
    Post.Routine = NULL;
    if (Routine)
        Routine(Post.Context, Post.Event);
    HOST_CHECK_MSG(KeReadStateEvent((PKEVENT)Object), "%s: the event of the posted read is not set", Case->Name);
    return STATUS_SUCCESS;
}

static VOID CheckRead(BOOLEAN Cached)
{
    Reads++;
    HOST_CHECK_MSG(Cached == Case->Cached, "%s: the read took the wrong path", Case->Name);
    HOST_CHECK_MSG(ExIsResourceAcquiredSharedLite(Lock) == 1, "%s: the worker reads with the resource held %u times",
                   Case->Name, (unsigned)ExIsResourceAcquiredSharedLite(Lock));
}

NTSTATUS VfatReadDiskPartial(PVFAT_IRP_CONTEXT IrpContext, PLARGE_INTEGER ReadOffset, ULONG ReadLength, ULONG BufferOffset, BOOLEAN Wait)
{
    CheckRead(FALSE);
    return ReadResult;
}

BOOLEAN NTAPI CcCopyRead(PFILE_OBJECT FileObject, PLARGE_INTEGER FileOffset, ULONG Length, BOOLEAN Wait, PVOID Buffer, PIO_STATUS_BLOCK IoStatus)
{
    CheckRead(TRUE);
    IoStatus->Status = ReadResult;
    IoStatus->Information = NT_SUCCESS(ReadResult) ? Length : 0;
    return TRUE;
}

VOID NTAPI CcInitializeCacheMap(PFILE_OBJECT FileObject, PCC_FILE_SIZES FileSizes, BOOLEAN PinAccess, PCACHE_MANAGER_CALLBACKS Callbacks,
                                PVOID LazyWriteContext)
{
}

ULONG_PTR NTAPI IoGetRemainingStackSize(VOID) { return 0x100; }
NTSTATUS VfatLockUserBuffer(PIRP Irp, ULONG Length, LOCK_OPERATION Operation) { return STATUS_SUCCESS; }
PVOID VfatGetUserBuffer(PIRP Irp, BOOLEAN Paging) { return NULL; }
BOOLEAN NTAPI FsRtlCheckLockForReadAccess(PFILE_LOCK FileLock, PIRP Irp) { return TRUE; }

static VOID PostedRead(const READ_CASE *Read, NTSTATUS Result)
{
    static DEVICE_EXTENSION Volume;
    static STATISTICS Statistics[1];
    static UCHAR Attributes = FILE_ATTRIBUTE_ARCHIVE;
    static VFATFCB Fcb;
    static DEVICE_OBJECT Device;
    static FILE_OBJECT File;
    static IO_STACK_LOCATION Stack;
    static IRP Irp;
    VFAT_IRP_CONTEXT Context;
    NTSTATUS Status;

    memset(&Volume, 0, sizeof(Volume));
    memset(&Fcb, 0, sizeof(Fcb));
    memset(&File, 0, sizeof(File));
    memset(&Irp, 0, sizeof(Irp));
    memset(&Context, 0, sizeof(Context));
    Volume.FatInfo.BytesPerSector = 512;
    Volume.FatInfo.BytesPerCluster = 512;
    Volume.Statistics = Statistics;
    ExInitializeResourceLite(&Volume.DirResource);
    ExInitializeResourceLite(&Fcb.MainResource);
    ExInitializeResourceLite(&Fcb.PagingIoResource);
    Fcb.Attributes = &Attributes;
    Fcb.Flags = Read->FcbFlags;
    Fcb.RFCB.FileSize.QuadPart = 8192;
    File.FsContext = &Fcb;
    File.FsContext2 = &Fcb;
    File.Flags = FO_SYNCHRONOUS_IO;
    File.CurrentByteOffset.QuadPart = OLD_POSITION;
    Irp.Flags = Read->IrpFlags;
    Stack.Parameters.Read.Length = READ_LENGTH;
    Stack.Parameters.Read.ByteOffset.QuadPart = READ_OFFSET;
    Context.Irp = &Irp;
    Context.DeviceObject = &Device;
    Context.DeviceExt = &Volume;
    Context.FileObject = &File;
    Context.Stack = &Stack;

    Case = Read;
    ReadResult = Result;
    Posts = Reads = 0;
    Lock = Read->FcbFlags & FCB_IS_VOLUME ? &Volume.DirResource
         : Read->IrpFlags & IRP_PAGING_IO ? &Fcb.PagingIoResource : &Fcb.MainResource;
    Status = VfatRead(&Context);
    HOST_CHECK_MSG(Posts == 1 && Reads == 1, "%s: %u posts, %u reads", Read->Name, (unsigned)Posts, (unsigned)Reads);
    HOST_CHECK_MSG(Post.Paging == BooleanFlagOn(Read->IrpFlags, IRP_PAGING_IO), "%s: posted to the wrong thread", Read->Name);
    HOST_CHECK_MSG(ExIsResourceAcquiredSharedLite(Lock) == 0, "%s: the caller returns with the resource held %u times", Read->Name,
                   (unsigned)ExIsResourceAcquiredSharedLite(Lock));
    HOST_CHECK_MSG(Status == Result && Irp.IoStatus.Status == Result, "%s: the read gave 0x%08x and returned 0x%08x", Read->Name,
                   (unsigned)Result, (unsigned)Status);
    HOST_CHECK_MSG(Context.PriorityBoost == (NT_SUCCESS(Result) ? IO_DISK_INCREMENT : 0), "%s, 0x%08x: priority boost %d", Read->Name,
                   (unsigned)Result, Context.PriorityBoost);
    HOST_CHECK_MSG(File.CurrentByteOffset.QuadPart ==
                   (NT_SUCCESS(Result) && !Post.Paging ? READ_OFFSET + READ_LENGTH : OLD_POSITION),
                   "%s, 0x%08x: the file position is %lld", Read->Name, (unsigned)Result, (long long)File.CurrentByteOffset.QuadPart);
}

int main(void)
{
    ULONG i;

    GlobalData.NumberProcessors = 1;
    VfatGlobalData = &GlobalData;
    for (i = 0; i < RTL_NUMBER_OF(Cases); i++)
    {
        PostedRead(&Cases[i], STATUS_SUCCESS);
        PostedRead(&Cases[i], STATUS_DEVICE_DATA_ERROR);
    }
    return HOST_CHECK_DONE();
}
