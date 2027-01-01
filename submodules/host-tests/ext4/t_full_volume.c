/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A cached write that fails on a full ext4 volume takes nothing from other files and leaves its own file as it was
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/filesystems/ext4/ext4p.h"
#include "drivers/filesystems/ext4/driver.c"
#include "drivers/filesystems/ext4/device.c"
#include "drivers/filesystems/ext4/volume.c"
#include "drivers/filesystems/ext4/fcb.c"
#include "drivers/filesystems/ext4/read.c"
#include "drivers/filesystems/ext4/write.c"
#include "drivers/filesystems/ext4/fastio.c"
#include <hostrt.h>
#include <pthread.h>
#include <semaphore.h>

#define DISK_BYTES (64 * 1024 * 1024)
#define FREE_BYTES 0x40000
#define FILE_BYTES (4 * FREE_BYTES)
#define PAGES      (FILE_BYTES / PAGE_SIZE)
#define SKIPPED    77

int system(const char *command);

/* When the cache manager writes the pages of the file, seen from the write that fails */
typedef enum _LAZY_WRITE
{
    LazyWriteNever,
    LazyWriteUnderWay,
    LazyWriteBeforeLock
} LAZY_WRITE;

typedef struct _TEST_FILE
{
    FILE_OBJECT Object;
    PEXT4_FCB Fcb;
    DECLSPEC_ALIGN(PAGE_SIZE) UCHAR Cache[FILE_BYTES];
    BOOLEAN Dirty[PAGES];
} TEST_FILE, *PTEST_FILE;

static UCHAR Disk[DISK_BYTES];
static DECLSPEC_ALIGN(PAGE_SIZE) UCHAR Data[FILE_BYTES], Found[FILE_BYTES];
static TEST_FILE File, Other, Filler;
static DEVICE_OBJECT Target, Volume;
static EXT4_VCB Vcb;
static const char *Layout;

static LAZY_WRITE Lazy;
static pthread_t LazyWriter;
static sem_t Resume, Paused;
static BOOLEAN Running, PauseAtDevice, Failing;
static ULONG OtherLength, PagesWritten;
static _Thread_local BOOLEAN InLazyWriter;

NTSTATUS IofCallDriver(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    PIO_STACK_LOCATION Stack;
    ULONGLONG Offset;
    ULONG Length;

    IoSetNextIrpStackLocation(Irp);
    Stack = IoGetCurrentIrpStackLocation(Irp);
    Length = Stack->Parameters.Read.Length;
    Offset = (ULONGLONG)Stack->Parameters.Read.ByteOffset.QuadPart;
    HOST_CHECK(Offset + Length <= DISK_BYTES && Offset % 512 == 0 && Length % 512 == 0);
    if (InLazyWriter && PauseAtDevice && Stack->MajorFunction == IRP_MJ_WRITE &&
        (PUCHAR)Irp->UserBuffer >= File.Cache && (PUCHAR)Irp->UserBuffer < File.Cache + FILE_BYTES)
    {
        PauseAtDevice = FALSE;
        sem_post(&Paused);
        sem_wait(&Resume);
    }
    if (Stack->MajorFunction == IRP_MJ_READ)
        RtlCopyMemory(Irp->UserBuffer, &Disk[Offset], Length);
    else
        RtlCopyMemory(&Disk[Offset], Irp->UserBuffer, Length);
    Irp->IoStatus.Status = STATUS_SUCCESS;
    Irp->IoStatus.Information = Length;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return STATUS_SUCCESS;
}

BOOLEAN NTAPI MmCanFileBeTruncated(PSECTION_OBJECT_POINTERS SectionPointer, PLARGE_INTEGER NewFileSize)
{
    return TRUE;
}

VOID NTAPI FsRtlInitializeFileLock(PFILE_LOCK FileLock, PCOMPLETE_LOCK_IRP_ROUTINE CompleteLockIrpRoutine, PUNLOCK_ROUTINE UnlockRoutine)
{
}

VOID NTAPI FsRtlUninitializeFileLock(PFILE_LOCK FileLock)
{
}

VOID NTAPI FsRtlTeardownPerStreamContexts(PFSRTL_ADVANCED_FCB_HEADER AdvancedHeader)
{
}

BOOLEAN NTAPI FsRtlCheckLockForWriteAccess(PFILE_LOCK FileLock, PIRP Irp)
{
    return TRUE;
}

VOID NTAPI IoSetTopLevelIrp(PIRP Irp)
{
}

static NTSTATUS WriteFile(PTEST_FILE Written, ULONG Flags, ULONG Offset, PVOID Buffer, ULONG Length, PULONG_PTR Information)
{
    PIRP Irp = IoAllocateIrp(1, FALSE);
    PIO_STACK_LOCATION Stack;
    PMDL Mdl = IoAllocateMdl(Buffer, Length, FALSE, FALSE, Irp);
    NTSTATUS Status;

    MmBuildMdlForNonPagedPool(Mdl);
    IoSetNextIrpStackLocation(Irp);
    Stack = IoGetCurrentIrpStackLocation(Irp);
    Stack->MajorFunction = IRP_MJ_WRITE;
    Stack->FileObject = &Written->Object;
    Stack->Parameters.Write.Length = Length;
    Stack->Parameters.Write.ByteOffset.QuadPart = Offset;
    Irp->Flags = Flags;
    Status = Ext4DispatchWrite(&Volume, Irp);
    *Information = Irp->IoStatus.Information;
    IoFreeMdl(Mdl);
    Irp->MdlAddress = NULL;
    IoFreeIrp(Irp);
    return Status;
}

static PVOID WriteDirtyPages(PVOID Context)
{
    ULONG_PTR Information;
    ULONG Page;

    InLazyWriter = TRUE;
    HOST_CHECK(Ext4Global.CacheCallbacks.AcquireForLazyWrite(File.Fcb, TRUE));
    for (Page = 0; Page < PAGES; Page++)
    {
        if (File.Dirty[Page] &&
            NT_SUCCESS(WriteFile(&File, IRP_PAGING_IO | IRP_NOCACHE, Page * PAGE_SIZE, &File.Cache[Page * PAGE_SIZE], PAGE_SIZE,
                                 &Information)))
        {
            File.Dirty[Page] = FALSE;
            PagesWritten++;
        }
    }
    Ext4Global.CacheCallbacks.ReleaseFromLazyWrite(File.Fcb);
    PauseAtDevice = FALSE;
    sem_post(&Paused);
    return NULL;
}

/* Runs the lazy writer until its first page is on the way to the disk, or until it is done */
static VOID StartLazyWriter(BOOLEAN Pause)
{
    PauseAtDevice = Pause;
    HOST_CHECK(pthread_create(&LazyWriter, NULL, WriteDirtyPages, NULL) == 0);
    sem_wait(&Paused);
    Running = TRUE;
}

static VOID FinishLazyWriter(VOID)
{
    if (!Running)
        return;
    Running = FALSE;
    sem_post(&Resume);
    HOST_CHECK(pthread_join(LazyWriter, NULL) == 0);
    while (sem_trywait(&Resume) == 0 || sem_trywait(&Paused) == 0)
        ;
}

/* Another program writes to its file as long as the volume has room */
static VOID WriteOther(VOID)
{
    ULONG_PTR Information;

    while (OtherLength < FREE_BYTES &&
           NT_SUCCESS(WriteFile(&Other, IRP_NOCACHE, OtherLength, &Other.Cache[OtherLength], PAGE_SIZE, &Information)))
    {
        OtherLength += PAGE_SIZE;
    }
}

BOOLEAN __real_ExAcquireResourceExclusiveLite(PERESOURCE Resource, BOOLEAN Wait);

/* The lock is free at once, or its holder and other programs go on until it is */
BOOLEAN __wrap_ExAcquireResourceExclusiveLite(PERESOURCE Resource, BOOLEAN Wait)
{
    if (Failing && !InLazyWriter && File.Fcb != NULL && Resource == &File.Fcb->PagingIoResource)
    {
        if (Lazy == LazyWriteBeforeLock)
        {
            StartLazyWriter(FALSE);
        }
        else if (Running)
        {
            HOST_CHECK(Resource->ActiveCount != 0);
            WriteOther();
        }
        FinishLazyWriter();
    }
    return __real_ExAcquireResourceExclusiveLite(Resource, Wait);
}

VOID NTAPI CcInitializeCacheMap(PFILE_OBJECT FileObject, PCC_FILE_SIZES FileSizes, BOOLEAN PinAccess, PCACHE_MANAGER_CALLBACKS Callbacks,
                                PVOID LazyWriteContext)
{
    HOST_CHECK(Callbacks == &Ext4Global.CacheCallbacks && LazyWriteContext == CONTAINING_RECORD(FileObject, TEST_FILE, Object)->Fcb);
    FileObject->PrivateCacheMap = FileObject;
    FileObject->SectionObjectPointer->SharedCacheMap = FileObject;
}

VOID NTAPI CcSetFileSizes(PFILE_OBJECT FileObject, PCC_FILE_SIZES FileSizes)
{
    PTEST_FILE Cached = CONTAINING_RECORD(FileObject, TEST_FILE, Object);
    ULONG Page;

    for (Page = BYTES_TO_PAGES(FileSizes->FileSize.QuadPart); Page < PAGES; Page++)
        Cached->Dirty[Page] = FALSE;
}

BOOLEAN NTAPI CcCopyWrite(PFILE_OBJECT FileObject, PLARGE_INTEGER FileOffset, ULONG Length, BOOLEAN Wait, PVOID Buffer)
{
    PTEST_FILE Cached = CONTAINING_RECORD(FileObject, TEST_FILE, Object);
    ULONG Offset = (ULONG)FileOffset->QuadPart, Page;

    RtlCopyMemory(&Cached->Cache[Offset], Buffer, Length);
    for (Page = Offset / PAGE_SIZE; Page * PAGE_SIZE < Offset + Length; Page++)
        Cached->Dirty[Page] = TRUE;
    Failing = TRUE;
    if (Lazy == LazyWriteUnderWay)
        StartLazyWriter(TRUE);
    return TRUE;
}

static VOID SetEnd(PTEST_FILE Changed, ULONGLONG Size)
{
    KeEnterCriticalRegion();
    ExAcquireResourceExclusiveLite(&Changed->Fcb->MainResource, TRUE);
    HOST_CHECK(Ext4SetFileSize(Changed->Fcb, &Changed->Object, Size) == STATUS_SUCCESS);
    ExReleaseResourceLite(&Changed->Fcb->MainResource);
    KeLeaveCriticalRegion();
}

static ULONGLONG FreeBlocks(VOID)
{
    E4_STATFS Stat;

    HOST_CHECK(E4StatFs(&Vcb.Core, &Stat) == EOK);
    return Stat.FreeBlocks;
}

static VOID CheckFile(PTEST_FILE Checked, const char *Name, ULONG Size, UCHAR Value)
{
    E4_ATTR Attributes;
    ULONG i, Wrong = 0, First = 0;

    HOST_CHECK(E4GetAttr(&Vcb.Core, Checked->Fcb->Inode, &Attributes) == EOK);
    HOST_CHECK_MSG(Checked->Fcb->Header.FileSize.QuadPart == Size && Checked->Fcb->Attr.Size == Size && Attributes.Size == Size,
                   "%s, lazy write %d: %s is 0x%X long: header 0x%llX, attributes 0x%llX, inode 0x%llX", Layout, Lazy, Name, (unsigned)Size,
                   (unsigned long long)Checked->Fcb->Header.FileSize.QuadPart, (unsigned long long)Checked->Fcb->Attr.Size,
                   (unsigned long long)Attributes.Size);
    if (Size == 0)
        return;
    HOST_CHECK(Ext4ReadFileData(Checked->Fcb, 0, Found, Size) == STATUS_SUCCESS);
    for (i = 0; i < Size; i++)
    {
        if (Found[i] != Value && Wrong++ == 0)
            First = i;
    }
    HOST_CHECK_MSG(Wrong == 0, "%s, lazy write %d: %s: %u bytes are wrong, the first is 0x%X with 0x%02X", Layout, Lazy, Name,
                   (unsigned)Wrong, (unsigned)First, Found[First]);
}

/* The volume has less room than the write needs */
static VOID FailWrite(LAZY_WRITE When, ULONG OldSize)
{
    ULONG_PTR Information;
    ULONGLONG Free;

    Lazy = LazyWriteNever;
    RtlFillMemory(Data, sizeof(Data), 'F');
    SetEnd(&File, 0);
    if (OldSize != 0)
        HOST_CHECK(WriteFile(&File, IRP_NOCACHE, 0, Data, OldSize, &Information) == STATUS_SUCCESS && Information == OldSize);
    Free = FreeBlocks();
    HOST_CHECK(Free * Vcb.BlockSize >= FREE_BYTES / 4 && Free * Vcb.BlockSize < FILE_BYTES / 2);

    Lazy = When;
    OtherLength = PagesWritten = 0;
    RtlFillMemory(Data, sizeof(Data), 'N');
    HOST_CHECK(WriteFile(&File, 0, OldSize, Data, FILE_BYTES - OldSize, &Information) == STATUS_DISK_FULL && Information == 0);
    FinishLazyWriter();
    Failing = FALSE;
    HOST_CHECK(When == LazyWriteNever || PagesWritten != 0);
    CheckFile(&File, "the file", OldSize, 'F');
    CheckFile(&Other, "the other file", OtherLength, 'O');

    WriteOther();
    HOST_CHECK(OtherLength != 0);
    CheckFile(&File, "the file, room used", OldSize, 'F');
    CheckFile(&Other, "the other file, room used", OtherLength, 'O');
    SetEnd(&Other, 0);
    HOST_CHECK_MSG(FreeBlocks() == Free, "%s, lazy write %d: %llu blocks are free, not %llu", Layout, Lazy,
                   (unsigned long long)FreeBlocks(), (unsigned long long)Free);
}

static VOID MountCore(VOID)
{
    ULONG i;

    RtlZeroMemory(&Vcb, sizeof(Vcb));
    Target.StackSize = 1;
    Vcb.Signature = EXT4_VCB_SIGNATURE;
    Vcb.TargetDeviceObject = &Target;
    Vcb.References = 1;
    Vcb.DeviceSectorSize = 512;
    Vcb.PartitionLength = DISK_BYTES;
    ExInitializeResourceLite(&Vcb.Resource);
    ExInitializeResourceLite(&Vcb.CoreLock);
    for (i = 0; i < EXT4_FCB_BUCKETS; i++)
        InitializeListHead(&Vcb.FcbTable[i]);
    KeInitializeTimer(&Vcb.FlushTimer);
    Vcb.CoreDirty = 1;
    Vcb.SectorBuffer = ExAllocatePoolWithTag(NonPagedPool, 512, TAG_EXT4);
    Vcb.DeviceInterface.open = Ext4DeviceOpen;
    Vcb.DeviceInterface.close = Ext4DeviceClose;
    Vcb.DeviceInterface.bread = Ext4DeviceRead;
    Vcb.DeviceInterface.bwrite = Ext4DeviceWrite;
    Vcb.DeviceInterface.ph_bsize = 512;
    Vcb.DeviceInterface.ph_bcnt = DISK_BYTES / 512;
    Vcb.DeviceInterface.ph_bbuf = Vcb.SectorBuffer;
    Vcb.DeviceInterface.p_user = &Vcb;
    Vcb.Core.Device.bdif = &Vcb.DeviceInterface;
    Vcb.Core.Device.part_size = DISK_BYTES;
    Vcb.Core.Now = Ext4CoreNow;
    HOST_CHECK(E4Mount(&Vcb.Core, FALSE, EXT4_CACHE_BLOCKS) == EOK);
    Vcb.CoreMounted = TRUE;
    Vcb.BlockSize = Vcb.Core.BlockSize;
    Vcb.Writable = !Vcb.Core.ReadOnly;
}

static VOID OpenFile(PTEST_FILE Opened, PCSTR Name)
{
    E4_ATTR Attributes = { .Mode = E4_S_IFREG | 0644 };
    ULONG Inode;

    RtlZeroMemory(Opened, sizeof(*Opened));
    HOST_CHECK(E4Create(&Vcb.Core, E4_ROOT_INODE, Name, strlen(Name), &Attributes, &Inode) == EOK);
    HOST_CHECK(Ext4GetFcb(&Vcb, Inode, &Opened->Fcb) == STATUS_SUCCESS);
    Opened->Fcb->OpenHandles = 1;
    Opened->Object.FsContext = Opened->Fcb;
    Opened->Object.SectionObjectPointer = &Opened->Fcb->SectionObjectPointers;
}

static VOID CloseFile(PTEST_FILE Closed)
{
    Closed->Fcb->OpenHandles = 0;
    Closed->Fcb->SectionObjectPointers.SharedCacheMap = NULL;
    Ext4DereferenceFcb(Closed->Fcb);
    Closed->Fcb = NULL;
}

/* Leaves a volume with FREE_BYTES of room. A file without extents keeps its indirect blocks when it is cut, so both
 * files get theirs before */
static VOID FillVolume(VOID)
{
    ULONGLONG Size = 0, Step;

    HOST_CHECK(Ext4AllocateRange(File.Fcb, 0, FREE_BYTES, FREE_BYTES) == STATUS_SUCCESS);
    HOST_CHECK(Ext4AllocateRange(Other.Fcb, 0, FREE_BYTES, FREE_BYTES) == STATUS_SUCCESS);
    SetEnd(&File, 0);
    SetEnd(&Other, 0);
    for (Step = DISK_BYTES; Step >= Vcb.BlockSize; Step /= 2)
    {
        if (FreeBlocks() * Vcb.BlockSize < FREE_BYTES + Step)
            continue;
        HOST_CHECK(Ext4AllocateRange(Filler.Fcb, Size, Step, Size + Step) == STATUS_SUCCESS);
        Size += Step;
        SetEnd(&Filler, Size);
    }
}

static VOID Run(VOID)
{
    static const ULONG Sizes[] = { 0, PAGE_SIZE, 0x5000, FREE_BYTES / 2 };
    ULONG i;

    MountCore();
    KeEnterCriticalRegion();
    ExAcquireResourceExclusiveLite(&Vcb.Resource, TRUE);
    OpenFile(&File, "file.bin");
    OpenFile(&Other, "other.bin");
    OpenFile(&Filler, "filler.bin");
    ExReleaseResourceLite(&Vcb.Resource);
    KeLeaveCriticalRegion();
    RtlFillMemory(Other.Cache, sizeof(Other.Cache), 'O');
    FillVolume();
    for (i = 0; i < RTL_NUMBER_OF(Sizes); i++)
    {
        FailWrite(LazyWriteNever, Sizes[i]);
        FailWrite(LazyWriteUnderWay, Sizes[i]);
        FailWrite(LazyWriteBeforeLock, Sizes[i]);
    }
    CloseFile(&File);
    CloseFile(&Other);
    CloseFile(&Filler);
    HOST_CHECK(E4Unmount(&Vcb.Core) == EOK);
    ExFreePoolWithTag(Vcb.SectorBuffer, TAG_EXT4);
}

static BOOLEAN Image(PCSTR Path, PCSTR Mode)
{
    FILE *Stream = fopen(Path, Mode);
    BOOLEAN Done;

    if (Stream == NULL)
        return FALSE;
    Done = (Mode[0] == 'r' ? fread(Disk, sizeof(Disk), 1, Stream) : fwrite(Disk, sizeof(Disk), 1, Stream)) == 1;
    return fclose(Stream) == 0 && Done;
}

int main(void)
{
    static const char *Layouts[] = { "", "-b 1024", "-t ext2", "-b 65536" };
    static const char Path[] = "ext4_full_volume.img";
    char Command[200];
    ULONG i;

    if (system("PATH=\"$PATH:/usr/sbin:/sbin\"; command -v mkfs.ext4 > /dev/null && command -v e2fsck > /dev/null") != 0)
        return SKIPPED;
    sem_init(&Resume, 0, 0);
    sem_init(&Paused, 0, 0);
    Ext4InitializeFastIo(&Ext4Global.FastIoDispatch, &Ext4Global.CacheCallbacks);
    for (i = 0; i < RTL_NUMBER_OF(Layouts); i++)
    {
        Layout = Layouts[i][0] != 0 ? Layouts[i] : "default";
        RtlZeroMemory(Disk, sizeof(Disk));
        snprintf(Command, sizeof(Command), "PATH=\"$PATH:/usr/sbin:/sbin\" mkfs.ext4 -q -F -E nodiscard %s %s > /dev/null 2>&1",
                 Layouts[i], Path);
        HOST_CHECK(Image(Path, "wb") && system(Command) == 0 && Image(Path, "rb"));
        Run();
        snprintf(Command, sizeof(Command), "PATH=\"$PATH:/usr/sbin:/sbin\" e2fsck -fn %s > /dev/null 2>&1", Path);
        HOST_CHECK_MSG(Image(Path, "wb") && system(Command) == 0, "%s: e2fsck finds faults", Layout);
    }
    remove(Path);
    return HOST_CHECK_DONE();
}
