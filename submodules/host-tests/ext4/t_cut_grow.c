/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What a cut takes from a file on a used ext4 volume, and what its new blocks held before, does not show when it grows
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/filesystems/ext4/ext4p.h"
#include "drivers/filesystems/ext4/driver.c"
#include "drivers/filesystems/ext4/device.c"
#include "drivers/filesystems/ext4/volume.c"
#include "drivers/filesystems/ext4/fcb.c"
#include "drivers/filesystems/ext4/read.c"
#include "drivers/filesystems/ext4/write.c"
#include <hostrt.h>

#define DISK_BYTES (64 * 1024 * 1024)
#define FILE_BYTES 0x90000
#define PAGES      (FILE_BYTES / PAGE_SIZE)
#define FILES      3
#define OLD        0xEE
#define SKIPPED    77

int system(const char *command);

typedef struct _TEST_FILE
{
    FILE_OBJECT Object;
    PEXT4_FCB Fcb;
    UCHAR Cache[FILE_BYTES];
    BOOLEAN Valid[PAGES], Dirty[PAGES];
    UCHAR Expected[FILE_BYTES];
    ULONG Size;
} TEST_FILE, *PTEST_FILE;

static UCHAR Disk[DISK_BYTES];
static UCHAR Data[FILE_BYTES], Found[FILE_BYTES];
static TEST_FILE Files[FILES];
static DEVICE_OBJECT Target;
static EXT4_VCB Vcb;
static const char *Layout;
static ULONG Seed = 1;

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

/* The cache of one file: whole pages, read and written through the driver */
static PUCHAR CachePage(PTEST_FILE File, ULONG Page)
{
    PUCHAR Address = &File->Cache[Page * PAGE_SIZE];

    if (!File->Valid[Page])
        HOST_CHECK(Ext4ReadFileData(File->Fcb, (ULONGLONG)Page * PAGE_SIZE, Address, PAGE_SIZE) == STATUS_SUCCESS);
    File->Valid[Page] = TRUE;
    return Address;
}

static VOID FlushPage(PTEST_FILE File, ULONG Page)
{
    ULONGLONG Size = (ULONGLONG)File->Fcb->Header.FileSize.QuadPart, Offset = (ULONGLONG)Page * PAGE_SIZE;

    if (File->Dirty[Page] && Offset < Size)
    {
        HOST_CHECK(Ext4WriteFileData(File->Fcb, Offset, &File->Cache[Offset], (ULONG)min(Size - Offset, PAGE_SIZE), Size) ==
                   STATUS_SUCCESS);
    }
    File->Dirty[Page] = FALSE;
}

VOID NTAPI CcInitializeCacheMap(PFILE_OBJECT FileObject, PCC_FILE_SIZES FileSizes, BOOLEAN PinAccess, PCACHE_MANAGER_CALLBACKS Callbacks,
                                PVOID LazyWriteContext)
{
    FileObject->PrivateCacheMap = FileObject;
    FileObject->SectionObjectPointer->SharedCacheMap = FileObject;
}

VOID NTAPI CcSetFileSizes(PFILE_OBJECT FileObject, PCC_FILE_SIZES FileSizes)
{
    PTEST_FILE File = CONTAINING_RECORD(FileObject, TEST_FILE, Object);
    ULONG Size = (ULONG)FileSizes->FileSize.QuadPart, Page = BYTES_TO_PAGES(Size);

    if (Size % PAGE_SIZE != 0 && File->Valid[Page - 1])
        RtlZeroMemory(&File->Cache[Size], PAGE_SIZE - Size % PAGE_SIZE);
    for (; Page < PAGES; Page++)
        File->Valid[Page] = File->Dirty[Page] = FALSE;
}

BOOLEAN NTAPI CcCopyWrite(PFILE_OBJECT FileObject, PLARGE_INTEGER FileOffset, ULONG Length, BOOLEAN Wait, PVOID Buffer)
{
    PTEST_FILE File = CONTAINING_RECORD(FileObject, TEST_FILE, Object);
    ULONG Offset = (ULONG)FileOffset->QuadPart, Page;

    for (Page = Offset / PAGE_SIZE; Page * PAGE_SIZE < Offset + Length; Page++)
    {
        CachePage(File, Page);
        File->Dirty[Page] = TRUE;
    }
    RtlCopyMemory(&File->Cache[Offset], Buffer, Length);
    return TRUE;
}

static ULONG Random(ULONG Limit)
{
    Seed = Seed * 1103515245 + 12345;
    return (Seed >> 8) % Limit;
}

static VOID Write(PTEST_FILE File, ULONG Offset, ULONG Length)
{
    BOOLEAN Extended;
    ULONG_PTR Information;
    PIRP Irp = IoAllocateIrp(1, FALSE);

    IoSetNextIrpStackLocation(Irp);
    IoGetCurrentIrpStackLocation(Irp)->FileObject = &File->Object;
    Irp->UserBuffer = Data;
    HOST_CHECK(Ext4CachedWrite(File->Fcb, &File->Object, Irp, Offset, Length, &Extended, &Information) == STATUS_SUCCESS &&
               Information == Length);
    IoFreeIrp(Irp);
    RtlCopyMemory(&File->Expected[Offset], Data, Length);
    File->Size = max(File->Size, Offset + Length);
}

static VOID SetEnd(PTEST_FILE File, ULONG Size)
{
    HOST_CHECK(Ext4SetFileSize(File->Fcb, &File->Object, Size) == STATUS_SUCCESS);
    if (Size < File->Size)
        RtlZeroMemory(&File->Expected[Size], File->Size - Size);
    File->Size = Size;
}

/* Drops the cache, so that the content comes from the volume */
static VOID Drop(PTEST_FILE File)
{
    ULONG Page;

    for (Page = 0; Page < PAGES; Page++)
        FlushPage(File, Page);
    RtlZeroMemory(File->Valid, sizeof(File->Valid));
}

static VOID Check(PTEST_FILE File, const char *What, ULONG Detail)
{
    ULONG i, Wrong = 0, First = 0;

    HOST_CHECK(File->Fcb->Header.FileSize.QuadPart == File->Size && File->Fcb->Attr.Size == File->Size);
    for (i = 0; i < File->Size; i += PAGE_SIZE)
        RtlCopyMemory(&Found[i], CachePage(File, i / PAGE_SIZE), PAGE_SIZE);
    for (i = 0; i < File->Size; i++)
    {
        if (Found[i] != File->Expected[i] && Wrong++ == 0)
            First = i;
    }
    HOST_CHECK_MSG(Wrong == 0, "%s: %s 0x%X: %u bytes are wrong, the first is 0x%X with 0x%02X", Layout, What, (unsigned)Detail,
                   (unsigned)Wrong, (unsigned)First, Found[First]);
}

static VOID CutAndGrow(PTEST_FILE File, ULONG Kept, BOOLEAN Flushed)
{
    RtlFillMemory(Data, FILE_BYTES, 'D');
    SetEnd(File, 0);
    Write(File, 0, FILE_BYTES);
    if (Flushed)
        Drop(File);
    SetEnd(File, Kept);
    SetEnd(File, FILE_BYTES);
    Check(File, "cut at", Kept);
    Drop(File);
    Check(File, "from the disk, cut at", Kept);
}

/* The pages of a file filled through a view are in memory without a cache map */
static VOID CutAndGrowUncached(PTEST_FILE File, ULONG Kept, BOOLEAN Flushed)
{
    ULONG Page;

    File->Object.PrivateCacheMap = NULL;
    File->Fcb->SectionObjectPointers.SharedCacheMap = NULL;
    SetEnd(File, 0);
    SetEnd(File, FILE_BYTES);
    RtlFillMemory(File->Expected, FILE_BYTES, 'D');
    RtlFillMemory(File->Cache, FILE_BYTES, 'D');
    for (Page = 0; Page < PAGES; Page++)
    {
        File->Valid[Page] = File->Dirty[Page] = TRUE;
        if (Flushed)
            FlushPage(File, Page);
    }
    SetEnd(File, Kept);
    SetEnd(File, FILE_BYTES);
    Check(File, "filled by a view, cut at", Kept);
    Drop(File);
    Check(File, "from the disk, filled by a view, cut at", Kept);
}

/* The pages next to a small write into a hole stay zeros */
static VOID WriteIntoHole(PTEST_FILE File, ULONG Offset)
{
    SetEnd(File, 0);
    SetEnd(File, FILE_BYTES);
    RtlFillMemory(Data, 100, 'W');
    Write(File, Offset, 100);
    Check(File, "written into a hole at", Offset);
    Drop(File);
    Check(File, "from the disk, written into a hole at", Offset);
}

static VOID ManyFiles(ULONG Rounds)
{
    ULONG Round, i;

    for (Round = 0; Round < Rounds; Round++)
    {
        PTEST_FILE File = &Files[Random(FILES)];
        ULONG Offset = Random(FILE_BYTES - 1), Length = 1 + Random(min(FILE_BYTES - Offset, 0x6000));

        switch (Random(6))
        {
            case 0:
                SetEnd(File, Offset);
                break;

            case 1:
                Drop(File);
                break;

            case 2:
                Check(File, "round", Round);
                break;

            case 3:
                FlushPage(File, Offset / PAGE_SIZE);
                break;

            default:
                RtlFillMemory(Data, Length, 1 + Random(250));
                Write(File, Offset, Length);
                break;
        }
    }
    for (i = 0; i < FILES; i++)
    {
        Drop(&Files[i]);
        Check(&Files[i], "at the end, file", i);
    }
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

static VOID Run(VOID)
{
    static const ULONG Cuts[] = { 0, 1, 0x200, 0x1000, 0x1c00, 0x9c05, 0x2ddd7, 0x44ce5, 0x7ffff };
    E4_ATTR Attributes = { .Mode = E4_S_IFREG | 0644 };
    char Name[] = "a.bin";
    ULONG i, Inode;

    MountCore();
    KeEnterCriticalRegion();
    ExAcquireResourceExclusiveLite(&Vcb.Resource, TRUE);
    RtlZeroMemory(Files, sizeof(Files));
    for (i = 0; i < FILES; i++, Name[0]++)
    {
        HOST_CHECK(E4Create(&Vcb.Core, E4_ROOT_INODE, Name, sizeof(Name) - 1, &Attributes, &Inode) == EOK);
        HOST_CHECK(Ext4GetFcb(&Vcb, Inode, &Files[i].Fcb) == STATUS_SUCCESS);
        Files[i].Object.SectionObjectPointer = &Files[i].Fcb->SectionObjectPointers;
        ExAcquireResourceExclusiveLite(&Files[i].Fcb->MainResource, TRUE);
    }
    for (i = 0; i < RTL_NUMBER_OF(Cuts) * 2; i++)
    {
        CutAndGrow(&Files[0], Cuts[i / 2], (i & 1) != 0);
        CutAndGrowUncached(&Files[0], Cuts[i / 2], (i & 1) != 0);
    }
    for (i = 0; i < RTL_NUMBER_OF(Cuts); i++)
        WriteIntoHole(&Files[0], Cuts[i]);
    ManyFiles(400);
    HOST_CHECK(E4Unmount(&Vcb.Core) == EOK);
}

static BOOLEAN Image(PCSTR Path, PCSTR Mode)
{
    FILE *File = fopen(Path, Mode);
    BOOLEAN Done;

    if (File == NULL)
        return FALSE;
    Done = (Mode[0] == 'r' ? fread(Disk, sizeof(Disk), 1, File) : fwrite(Disk, sizeof(Disk), 1, File)) == 1;
    return fclose(File) == 0 && Done;
}

int main(void)
{
    static const char *Layouts[] = { "", "-b 1024", "-t ext2", "-b 65536" };
    static const char Path[] = "ext4_cut_grow.img";
    char Command[200];
    ULONG i;

    if (system("PATH=\"$PATH:/usr/sbin:/sbin\"; command -v mkfs.ext4 > /dev/null && command -v e2fsck > /dev/null") != 0)
        return SKIPPED;
    for (i = 0; i < RTL_NUMBER_OF(Layouts); i++)
    {
        Layout = Layouts[i][0] != 0 ? Layouts[i] : "default";
        RtlFillMemory(Disk, sizeof(Disk), OLD);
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
