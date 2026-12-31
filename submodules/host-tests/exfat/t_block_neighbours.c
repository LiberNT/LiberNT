/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Sectors of an exFAT volume keep what was written next to a single sector, and a cut file loses its data
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/filesystems/exfat/exfat.h"
#include <hostrt.h>
#include "drivers/filesystems/exfat/misc.c"
#include "drivers/filesystems/exfat/rw.c"
#undef NDEBUG
#include "drivers/filesystems/exfat/info.c"

#define SECTOR     512
#define DISK_BYTES (16 * 1024 * 1024)
#define FILE_BYTES 0x90000
#define FILES      3
#define OLD        0xEE

static UCHAR Disk[DISK_BYTES];
static EXFAT_GLOBAL_DATA GlobalData;
PEXFAT_GLOBAL_DATA ExFatGlobalData = &GlobalData;
static EXFAT_VCB Vcb;
static DEVICE_OBJECT Storage;
static UCHAR Data[FILE_BYTES], Found[FILE_BYTES];
static UCHAR Expected[FILES][FILE_BYTES];
static ULONG Sizes[FILES];
static ULONG Seed = 1;
static ULONG Cluster;

/* How many bytes of the file its section holds, written through a view and not cached */
static ULONG InMemory;

NTSTATUS IofCallDriver(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    PIO_STACK_LOCATION Stack;
    ULONGLONG Offset;
    ULONG Length;
    PVOID Buffer;

    IoSetNextIrpStackLocation(Irp);
    Stack = IoGetCurrentIrpStackLocation(Irp);
    Length = Stack->Parameters.Read.Length;
    Offset = (ULONGLONG)Stack->Parameters.Read.ByteOffset.QuadPart;
    HOST_CHECK(Offset + Length <= DISK_BYTES && Offset % SECTOR == 0 && Length % SECTOR == 0);
    Buffer = MmGetMdlVirtualAddress(Irp->MdlAddress);
    if (Stack->MajorFunction == IRP_MJ_READ)
        RtlCopyMemory(Buffer, &Disk[Offset], Length);
    else
        RtlCopyMemory(&Disk[Offset], Buffer, Length);
    Irp->IoStatus.Status = STATUS_SUCCESS;
    Irp->IoStatus.Information = Length;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return STATUS_SUCCESS;
}

BOOLEAN NTAPI MmCanFileBeTruncated(PSECTION_OBJECT_POINTERS SectionPointer, PLARGE_INTEGER NewFileSize)
{
    return TRUE;
}

VOID NTAPI CcFlushCache(PSECTION_OBJECT_POINTERS SectionObjectPointer, PLARGE_INTEGER FileOffset, ULONG Length, PIO_STATUS_BLOCK IoStatus)
{
    IoStatus->Status = STATUS_SUCCESS;
}

VOID NTAPI CcSetFileSizes(PFILE_OBJECT FileObject, PCC_FILE_SIZES FileSizes)
{
    InMemory = (ULONG)min(InMemory, FileSizes->FileSize.QuadPart);
}

VOID NTAPI FsRtlInitializeFileLock(PFILE_LOCK FileLock, PCOMPLETE_LOCK_IRP_ROUTINE CompleteLockIrpRoutine, PUNLOCK_ROUTINE UnlockRoutine)
{
}

VOID NTAPI FsRtlUninitializeFileLock(PFILE_LOCK FileLock)
{
}

SIZE_T NTAPI MmSizeOfMdl(PVOID Base, SIZE_T Length)
{
    return sizeof(MDL) + sizeof(PFN_NUMBER) * ADDRESS_AND_SIZE_TO_SPAN_PAGES(Base, Length);
}

VOID NTAPI IoBuildPartialMdl(PMDL SourceMdl, PMDL TargetMdl, PVOID VirtualAddress, ULONG Length)
{
    ULONG_PTR First = (ULONG_PTR)MmGetMdlVirtualAddress(SourceMdl);

    HOST_CHECK((ULONG_PTR)VirtualAddress >= First && (ULONG_PTR)VirtualAddress + Length <= First + MmGetMdlByteCount(SourceMdl));
    HOST_CHECK(MmGetMdlVirtualAddress(TargetMdl) == VirtualAddress && MmGetMdlByteCount(TargetMdl) == Length);
}

VOID NTAPI ExSystemTimeToLocalTime(PLARGE_INTEGER SystemTime, PLARGE_INTEGER LocalTime)
{
    *LocalTime = *SystemTime;
}

VOID NTAPI ExLocalTimeToSystemTime(PLARGE_INTEGER LocalTime, PLARGE_INTEGER SystemTime)
{
    *SystemTime = *LocalTime;
}

VOID NTAPI RtlTimeToTimeFields(PLARGE_INTEGER Time, PTIME_FIELDS TimeFields)
{
    static const TIME_FIELDS Fields = { .Year = 2026, .Month = 12, .Day = 16 };

    *TimeFields = Fields;
}

BOOLEAN NTAPI RtlTimeFieldsToTime(PTIME_FIELDS TimeFields, PLARGE_INTEGER Time)
{
    Time->QuadPart = 0;
    return TRUE;
}

static ULONG Random(ULONG Limit)
{
    Seed = Seed * 1103515245 + 12345;
    return (Seed >> 8) % Limit;
}

static VOID Mount(BOOLEAN Format)
{
    static UCHAR Work[64 * 1024];
    MKFS_PARM Parameters = { FM_EXFAT | FM_SFD, 1, 8, 0, Cluster };
    TCHAR Path[3];

    HOST_CHECK(ExFatInitializeVcbIo(&Vcb) == STATUS_SUCCESS);
    ExFatBuildDrivePath(&Vcb, Path);
    if (Format)
        HOST_CHECK(f_mkfs(Path, &Parameters, Work, sizeof(Work)) == FR_OK);
    HOST_CHECK(f_mount(&Vcb.FileSystem, Path, 1) == FR_OK && Vcb.FileSystem.fs_type == FS_EXFAT);
    Vcb.BytesPerCluster = Vcb.FileSystem.csize * SECTOR;
    HOST_CHECK(Vcb.BytesPerCluster == Cluster);
}

static VOID Dismount(VOID)
{
    TCHAR Path[3];

    HOST_CHECK(ExFatFlushSectorCache(&Vcb) == STATUS_SUCCESS);
    ExFatBuildDrivePath(&Vcb, Path);
    f_mount(NULL, Path, 0);
    ExFatFreeSectorCache(&Vcb);
}

/* What the volume holds without the caches of the driver */
static VOID Remount(PEXFAT_FCB *Files, ULONG Count)
{
    ULONG i;

    for (i = 0; i < Count; i++)
        HOST_CHECK(ExFatCloseFcbFile(Files[i]) == FR_OK);
    Dismount();
    Mount(FALSE);
}

static PEXFAT_FCB NewFile(ULONG Number)
{
    WCHAR Name[] = L"\\a.bin";
    UNICODE_STRING Path = RTL_CONSTANT_STRING(Name);
    FILINFO Information = { .fattrib = AM_ARC };
    PEXFAT_FCB Fcb;
    FIL File;

    Name[1] = (WCHAR)(L'a' + Number);
    Path.Buffer = Name;
    Fcb = ExFatCreateFcb(&Vcb, &Path, &Information, FALSE);
    HOST_CHECK(f_open(&File, Fcb->FatPath, FA_CREATE_ALWAYS | FA_WRITE) == FR_OK && f_close(&File) == FR_OK);
    return Fcb;
}

static VOID Write(PEXFAT_FCB Fcb, ULONG Offset, ULONG Length)
{
    UINT Written = 0;

    HOST_CHECK(ExFatWriteFileData(Fcb, NULL, Data, Offset, Length, TRUE, &Written) == FR_OK && Written == Length);
    Fcb->Header.FileSize.QuadPart = f_size(&Fcb->FatFile);
}

static VOID SetEnd(PEXFAT_FCB Fcb, ULONG Size)
{
    EXFAT_CCB Ccb = { .DesiredAccess = FILE_WRITE_DATA };
    LARGE_INTEGER End = { .QuadPart = Size };

    HOST_CHECK(ExFatSetEndOfFile(Fcb, &Ccb, &End) == STATUS_SUCCESS);
    HOST_CHECK(f_size(&Fcb->FatFile) == Size && Fcb->Header.FileSize.QuadPart == Size);
}

/* Reads in pieces of whole sectors. Direct: into the pages of the request, as an uncached read and a page fault do */
static VOID CheckRead(PEXFAT_FCB Fcb, const UCHAR *Content, ULONG Size, ULONG Piece, BOOLEAN Direct, const char *What, ULONG Detail)
{
    ULONG Offset, Length, Wrong = 0, First = 0;
    IRP Irp = { 0 };
    UINT Read;

    RtlFillMemory(Found, Size, 0xCC);
    for (Offset = 0; Offset < Size; Offset += Piece)
    {
        Length = min(Piece, Size - Offset);
        if (Direct)
            Irp.MdlAddress = IoAllocateMdl(&Found[Offset], Length, FALSE, FALSE, NULL);
        HOST_CHECK(ExFatReadFileData(Fcb, Direct ? &Irp : NULL, &Found[Offset], Offset, Length, &Read) == FR_OK && Read == Length);
        if (Direct)
            IoFreeMdl(Irp.MdlAddress);
    }
    for (Offset = 0; Offset < Size; Offset++)
    {
        if (Found[Offset] != Content[Offset] && Wrong++ == 0)
            First = Offset;
    }
    HOST_CHECK_MSG(Wrong == 0, "clusters of %u, %s 0x%X: %u bytes are wrong, the first is 0x%X with 0x%02X", (unsigned)Cluster, What,
                   (unsigned)Detail, (unsigned)Wrong, (unsigned)First, Found[First]);
}

static VOID Check(PEXFAT_FCB Fcb, const UCHAR *Content, ULONG Size, ULONG Piece, const char *What, ULONG Detail)
{
    CheckRead(Fcb, Content, Size, Piece, FALSE, What, Detail);
    CheckRead(Fcb, Content, Size, Piece, TRUE, What, Detail);
}

/* The last page of a file, as the cache writes it: only up to the end of the file */
static VOID PartialLastSector(ULONG Size)
{
    PEXFAT_FCB File = NewFile(0);

    RtlFillMemory(Data, Size, 'D');
    Write(File, 0, Size);
    HOST_CHECK(f_sync(&File->FatFile) == FR_OK);
    Check(File, Data, Size, FILE_BYTES, "file of", Size);
    Check(File, Data, Size, SECTOR, "file by sectors of", Size);
    Remount(&File, 1);
    Check(File, Data, Size, FILE_BYTES, "file after a mount of", Size);
    ExFatDereferenceFcb(File);
}

static VOID CutAndGrow(ULONG Kept)
{
    PEXFAT_FCB File = NewFile(0);

    RtlFillMemory(Data, FILE_BYTES, 'D');
    Write(File, 0, FILE_BYTES);
    File->SectionObjectPointers.DataSectionObject = File;
    InMemory = FILE_BYTES;
    SetEnd(File, Kept);
    SetEnd(File, FILE_BYTES);
    HOST_CHECK_MSG(InMemory == Kept, "clusters of %u, cut at 0x%X: 0x%X bytes are in memory", (unsigned)Cluster, (unsigned)Kept,
                   (unsigned)InMemory);
    File->SectionObjectPointers.DataSectionObject = NULL;
    RtlZeroMemory(&Data[Kept], FILE_BYTES - Kept);
    Check(File, Data, FILE_BYTES, 0x10000, "cut at", Kept);
    Remount(&File, 1);
    Check(File, Data, FILE_BYTES, 0x10000, "after a mount, cut at", Kept);
    ExFatDereferenceFcb(File);
}

static VOID ManyFiles(ULONG Rounds)
{
    PEXFAT_FCB Files[FILES];
    ULONG Round, i;

    for (i = 0; i < FILES; i++)
    {
        Files[i] = NewFile(i);
        Sizes[i] = 0;
    }
    RtlZeroMemory(Expected, sizeof(Expected));

    for (Round = 0; Round < Rounds; Round++)
    {
        ULONG Which = Random(FILES), Offset = Random(FILE_BYTES - 1), Length = 1 + Random(min(FILE_BYTES - Offset, 0x6000));

        switch (Random(4))
        {
            case 0:
                if (Offset < Sizes[Which])
                    RtlZeroMemory(&Expected[Which][Offset], Sizes[Which] - Offset);
                SetEnd(Files[Which], Offset);
                Sizes[Which] = Offset;
                break;

            case 1:
                Check(Files[Which], Expected[Which], Sizes[Which], Random(2) ? SECTOR : 0x10000, "round", Round);
                break;

            default:
                RtlFillMemory(Data, Length, 1 + Random(250));
                Write(Files[Which], Offset, Length);
                RtlCopyMemory(&Expected[Which][Offset], Data, Length);
                Sizes[Which] = max(Sizes[Which], Offset + Length);
                break;
        }
        if (Round % 64 == 63)
            Remount(Files, FILES);
    }
    for (i = 0; i < FILES; i++)
    {
        Check(Files[i], Expected[i], Sizes[i], 0x10000, "at the end, file", i);
        ExFatDereferenceFcb(Files[i]);
    }
}

int main(void)
{
    static const ULONG Ends[] = { 1, 511, 512, 513, 1024, 1025, 3000, 3585, 4095, 4096, 4097, 5000, 8191, 0xF001, 0x10C05 };
    static const ULONG Cuts[] = { 0, 1, 0x200, 0x1000, 0x9c05, 0x2ddd7, 0x44ce5, 0x7ffff };
    ULONG i;

    Storage.StackSize = 1;
    ExInitializeResourceLite(&Vcb.Resource);
    ExInitializeResourceLite(&Vcb.FatFsResource);
    InitializeListHead(&Vcb.FcbListHead);
    InitializeListHead(&Vcb.NotifyListHead);
    ExInitializeNPagedLookasideList(&GlobalData.FatFsNameBufferLookaside, NULL, NULL, 0,
                                    sizeof(EXFAT_FATFS_ALLOCATION_HEADER) + EXFAT_FATFS_NAME_BUFFER_SIZE, 'nCxE', 0);
    Vcb.StorageDevice = &Storage;
    Vcb.BytesPerSector = SECTOR;
    Vcb.SectorShift = 9;
    Vcb.SectorCount = DISK_BYTES / SECTOR;
    Vcb.Mounted = TRUE;
    GlobalData.Volumes[0] = &Vcb;

    for (Cluster = SECTOR; Cluster <= 32768; Cluster *= 8)
    {
        RtlFillMemory(Disk, sizeof(Disk), OLD);
        Mount(TRUE);
        for (i = 0; i < RTL_NUMBER_OF(Ends); i++)
            PartialLastSector(Ends[i]);
        for (i = 0; i < RTL_NUMBER_OF(Cuts); i++)
            CutAndGrow(Cuts[i]);
        ManyFiles(2000);
        Dismount();
    }
    return HOST_CHECK_DONE();
}
