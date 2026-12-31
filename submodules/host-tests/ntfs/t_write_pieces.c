/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A large uncached write maps its buffer in pieces, and a failure in the middle leaves no stale size or cache
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/filesystems/ntfs_new/write.c"
#include <hostrt.h>

#define PIECE (16 * 1024 * 1024)
#define SECTOR 512
#define MAX_BYTES (2 * PIECE + PIECE / 2 + SECTOR)
#define START_OFFSET (3LL * PAGE_SIZE)
#define NEVER MAXULONG
#define CHANGED_FLAGS (FO_FILE_MODIFIED | FO_FILE_SIZE_CHANGED)
#define CHANGED_FILTER (FILE_NOTIFY_CHANGE_SIZE | FILE_NOTIFY_CHANGE_LAST_WRITE)

static UCHAR Data[MAX_BYTES + PAGE_SIZE];
static PFileContextBlock WrittenFile;
static PVolumeContextBlock WrittenVolume;
static LONG DirGeneration;
static FileRecordHeader RecordHeader;
static ULONG Maps, Mapped, FailMap, Writes, FailWrite, Refreshes, Purges, Copies, Completions;
static ULONG LargestMap, PurgeLength, Copied;
static ULONGLONG DiskBytes;
static LONGLONG PurgeOffset;
static BOOLEAN PurgeResult, WrongData, Growing;
static LONGLONG RecordBytes;
static ULONG SizesTakenBack;

BOOLEAN NTAPI KeAreApcsDisabled(VOID) { return TRUE; }
VOID FASTCALL ExfAcquirePushLockExclusive(PEX_PUSH_LOCK PushLock) { }
VOID FASTCALL ExfReleasePushLockExclusive(PEX_PUSH_LOCK PushLock) { }
BOOLEAN FASTCALL ExfAcquireRundownProtection(PEX_RUNDOWN_REF RunRef) { return TRUE; }
VOID FASTCALL ExfReleaseRundownProtection(PEX_RUNDOWN_REF RunRef) { }
BOOLEAN FASTCALL ExAcquireRundownProtection(PEX_RUNDOWN_REF RunRef) { return TRUE; }
VOID FASTCALL ExReleaseRundownProtection(PEX_RUNDOWN_REF RunRef) { }
PFileRecordHeader NtfsFileRecordGetHeader(NtfsFileRecord *FileRecord) { return &RecordHeader; }
BOOLEAN NtfsClustersCoverCacheBlocksKm(ULONGLONG ClusterBytes) { return FALSE; }
UINT8 NtfsVolumeGetSectorsPerCluster(PNtfsVolume Volume) { return 8; }
BOOLEAN NtfsVolumeIsReadOnly(PNtfsVolume Volume) { return FALSE; }
NTSTATUS NTAPI FsRtlCheckOplock(POPLOCK Oplock, PIRP Irp, PVOID Context, POPLOCK_WAIT_COMPLETE_ROUTINE Completion, POPLOCK_FS_PREPOST_IRP PostIrp) { return STATUS_SUCCESS; }
BOOLEAN NTAPI FsRtlCheckLockForWriteAccess(PFILE_LOCK FileLock, PIRP Irp) { return TRUE; }
VOID FASTCALL IofCompleteRequest(PIRP Irp, CCHAR PriorityBoost) { Completions++; }
NTSTATUS NtfsRefreshDirectoryRecord(PVolumeContextBlock VolCB, PFileContextBlock FileCB) { return STATUS_SUCCESS; }
NTSTATUS NtfsCommitFileRange(PVolumeContextBlock VolCB, PFileContextBlock FileCB, ULONGLONG FileOffset, ULONGLONG Length) { return STATUS_SUCCESS; }
ULONG NtfsUsnWriteReason(PFileContextBlock FileCB, LONGLONG Offset, ULONG Length, LONGLONG OldSize) { return 0; }
VOID NtfsUsnPostChange(PVolumeContextBlock VolCB, PFileContextBlock FileCB, ULONG Reason, PNTFS_USN_LINK Link) { }
BOOLEAN NTAPI CcCanIWrite(PFILE_OBJECT FileObject, ULONG BytesToWrite, BOOLEAN Wait, BOOLEAN Retrying) { return FALSE; }

VOID NTAPI CcFlushCache(PSECTION_OBJECT_POINTERS Sections, PLARGE_INTEGER FileOffset, ULONG Length, PIO_STATUS_BLOCK IoStatus)
{
    IoStatus->Status = STATUS_SUCCESS;
    IoStatus->Information = 0;
}

VOID NTAPI IoBuildPartialMdl(PMDL SourceMdl, PMDL TargetMdl, PVOID VirtualAddress, ULONG Length)
{
    ULONG_PTR Offset = (ULONG_PTR)VirtualAddress - (ULONG_PTR)MmGetMdlVirtualAddress(SourceMdl);

    HOST_CHECK(Offset + Length <= MmGetMdlByteCount(SourceMdl));
    HOST_CHECK(MmGetMdlVirtualAddress(TargetMdl) == VirtualAddress && MmGetMdlByteCount(TargetMdl) == Length);
    TargetMdl->MdlFlags |= MDL_PARTIAL;
}

/* The address space has room for one piece and no more */
PVOID NTAPI MmMapLockedPagesSpecifyCache(PMDL Mdl, KPROCESSOR_MODE AccessMode, MEMORY_CACHING_TYPE CacheType, PVOID RequestedAddress, ULONG BugCheckOnFailure, ULONG Priority)
{
    ULONG Length = MmGetMdlByteCount(Mdl);

    LargestMap = max(LargestMap, Length);
    if (Length > PIECE || Maps++ == FailMap)
        return NULL;
    Mapped++;
    Mdl->MappedSystemVa = MmGetMdlVirtualAddress(Mdl);
    Mdl->MdlFlags |= MDL_MAPPED_TO_SYSTEM_VA;
    if (Mdl->MdlFlags & MDL_PARTIAL)
        Mdl->MdlFlags |= MDL_PARTIAL_HAS_BEEN_MAPPED;
    return Mdl->MappedSystemVa;
}

VOID NTAPI MmUnmapLockedPages(PVOID BaseAddress, PMDL Mdl)
{
    HOST_CHECK(BaseAddress == Mdl->MappedSystemVa);
    Mapped--;
    Mdl->MdlFlags &= ~(MDL_MAPPED_TO_SYSTEM_VA | MDL_PARTIAL_HAS_BEEN_MAPPED);
}

NTSTATUS NtfsLockTransferBuffer(PIRP Irp, ULONG Length, LOCK_OPERATION Operation)
{
    return IoAllocateMdl(Irp->UserBuffer, Length, FALSE, FALSE, Irp) ? STATUS_SUCCESS : STATUS_INSUFFICIENT_RESOURCES;
}

NTSTATUS NtfsFileRecordWriteFileData(NtfsFileRecord *FileRecord, AttributeType Type, PWSTR Name, PUCHAR Buffer, PULONG Length, PLARGE_INTEGER Offset)
{
    if (Writes++ == FailWrite)
        return STATUS_DISK_FULL;
    WrongData |= Offset->QuadPart != START_OFFSET + (LONGLONG)DiskBytes || Buffer != Data + DiskBytes;
    DiskBytes += *Length;
    RecordBytes = max(RecordBytes, Offset->QuadPart + *Length);
    return STATUS_SUCCESS;
}

NTSTATUS NtfsFileRecordSetWriteSize(NtfsFileRecord *FileRecord, AttributeType Type, PWSTR Name, ULONGLONG Size, ULONGLONG Allocation)
{
    HOST_CHECK(ExIsResourceAcquiredExclusiveLite(&WrittenVolume->MetadataResource));
    RecordBytes = (LONGLONG)Size;
    SizesTakenBack++;
    return STATUS_SUCCESS;
}

NTSTATUS NtfsRefreshFileSizes(PVolumeContextBlock VolCB, PFileContextBlock FileCB, PFILE_OBJECT FileObject)
{
    HOST_CHECK(ExIsResourceAcquiredExclusiveLite(NtfsGetMainResource(FileCB)));
    HOST_CHECK(!ExIsResourceAcquiredSharedLite(&VolCB->MetadataResource));
    Refreshes++;
    if (Growing)
        NtfsGetCommonFcbHeader(FileCB)->FileSize.QuadPart = NtfsGetCommonFcbHeader(FileCB)->ValidDataLength.QuadPart = RecordBytes;
    return STATUS_SUCCESS;
}

BOOLEAN NtfsPurgeStreamCache(PFileContextBlock FileCB, PFILE_OBJECT FileObject, PLARGE_INTEGER Offset, ULONG Length)
{
    Purges++;
    PurgeOffset = Offset->QuadPart;
    PurgeLength = Length;
    return PurgeResult;
}

BOOLEAN NTAPI CcCopyWrite(PFILE_OBJECT FileObject, PLARGE_INTEGER FileOffset, ULONG Length, BOOLEAN Wait, PVOID Buffer)
{
    WrongData |= FileOffset->QuadPart != START_OFFSET + (LONGLONG)Copied || (PUCHAR)Buffer != Data + Copied;
    Copies++;
    Copied += Length;
    return TRUE;
}

typedef enum _SOURCE { UserBuffer, LockedMdl, LockedMdlCachedFile, SourceCount } SOURCE;

static ULONG PendingFilter;

static NTSTATUS Write(PDEVICE_OBJECT Device, PFILE_OBJECT Object, SOURCE Source, ULONG Length)
{
    ULONG Outstanding = HostPoolAllocations - HostPoolFrees;
    IO_STACK_LOCATION Stack = { 0 };
    IRP Irp = { 0 };
    NTSTATUS Status;

    Object->CurrentByteOffset.QuadPart = 0;
    Object->Flags = FO_SYNCHRONOUS_IO;
    WrittenFile->NotifyFilter = PendingFilter;
    WrittenFile->ArchivePending = FALSE;
    DirGeneration = WrittenVolume->DirGeneration;
    Stack.FileObject = Object;
    Stack.Flags = Source == LockedMdlCachedFile ? 0 : SL_WRITE_THROUGH;
    Stack.Parameters.Write.ByteOffset.QuadPart = START_OFFSET;
    Stack.Parameters.Write.Length = Length;
    Irp.UserBuffer = Data;
    Irp.RequestorMode = Source == UserBuffer ? UserMode : KernelMode;
    Irp.Tail.Overlay.CurrentStackLocation = &Stack;
    if (Source != UserBuffer)
        MmProbeAndLockPages(IoAllocateMdl(Data, Length, FALSE, FALSE, &Irp), KernelMode, IoReadAccess);
    Maps = Mapped = Writes = Refreshes = Purges = Copies = Completions = LargestMap = Copied = PurgeLength = SizesTakenBack = 0;
    DiskBytes = 0;
    WrongData = FALSE;

    Status = NtfsFsdWrite(Device, &Irp);

    HOST_CHECK(Irp.IoStatus.Status == Status && Completions == 1);
    HOST_CHECK(Irp.IoStatus.Information == (NT_SUCCESS(Status) ? Length : 0));
    HOST_CHECK(Object->CurrentByteOffset.QuadPart == (NT_SUCCESS(Status) ? START_OFFSET + Length : 0));
    HOST_CHECK(!WrongData);
    HOST_CHECK_MSG((Object->Flags & CHANGED_FLAGS) == (Writes ? CHANGED_FLAGS : 0),
                   "%u writes: the file flags are %x", (unsigned)Writes, (unsigned)Object->Flags);
    HOST_CHECK_MSG(WrittenFile->NotifyFilter == (PendingFilter | (Writes ? CHANGED_FILTER : 0)),
                   "%u writes: the pending changes are %x", (unsigned)Writes, (unsigned)WrittenFile->NotifyFilter);
    HOST_CHECK(Writes || !WrittenFile->ArchivePending);
    HOST_CHECK(WrittenVolume->DirGeneration == DirGeneration + (Writes != 0) + (LONG)SizesTakenBack);
    HOST_CHECK(!ExIsResourceAcquiredSharedLite(NtfsGetMainResource(WrittenFile)));
    HOST_CHECK_MSG(Mapped == (Length <= PIECE), "%u mappings are left", (unsigned)Mapped);
    IoFreeMdl(Irp.MdlAddress);
    HOST_CHECK(HostPoolAllocations - HostPoolFrees == Outstanding);
    return Status;
}

static void CheckDropped(PCSTR What, ULONG At, ULONG Length)
{
    if (!Writes)
    {
        HOST_CHECK_MSG(Refreshes == 0 && Purges == 0, "nothing was written: %u refreshes, %u purges",
                       (unsigned)Refreshes, (unsigned)Purges);
        return;
    }
    HOST_CHECK_MSG(Refreshes == 1, "%s %u failed: the sizes were read %u times", What, (unsigned)At, (unsigned)Refreshes);
    HOST_CHECK_MSG(Purges == 1 && PurgeOffset == START_OFFSET && PurgeLength == Length,
                   "%s %u failed: %u purges, the last of %x bytes", What, (unsigned)At, (unsigned)Purges, (unsigned)PurgeLength);
}

/* A write that makes the file longer and fails at one of its pieces leaves the size that the file had */
static void TestAppend(PDEVICE_OBJECT Device, PFILE_OBJECT Object, SOURCE Source)
{
    PFSRTL_ADVANCED_FCB_HEADER Header = NtfsGetCommonFcbHeader(WrittenFile);
    ULONG At;

    Growing = PurgeResult = TRUE;
    for (At = 0; At <= 2 * 3; At++)
    {
        BOOLEAN Fail = At < 2 * 3;

        FailMap = At % 2 ? NEVER : At / 2;
        FailWrite = At % 2 ? At / 2 : NEVER;
        if (!Fail)
            FailMap = NEVER;
        Header->FileSize.QuadPart = Header->ValidDataLength.QuadPart = Header->AllocationSize.QuadPart = RecordBytes = START_OFFSET;
        HOST_CHECK(NT_SUCCESS(Write(Device, Object, Source, MAX_BYTES)) == !Fail);
        HOST_CHECK_MSG(Header->FileSize.QuadPart == RecordBytes && RecordBytes == START_OFFSET + (Fail ? 0 : MAX_BYTES),
                       "source %u, %u pieces written: %llx bytes, %llx in the record", (unsigned)Source, (unsigned)Writes,
                       (long long)Header->FileSize.QuadPart, (long long)RecordBytes);
        HOST_CHECK(!Writes || (Purges == 1 && PurgeOffset == START_OFFSET && PurgeLength == MAX_BYTES));
    }
    Header->FileSize.QuadPart = Header->ValidDataLength.QuadPart = Header->AllocationSize.QuadPart = 0;
    Growing = FALSE;
}

int main(void)
{
    static const ULONG Lengths[] = { PIECE - SECTOR, PIECE, PIECE + SECTOR, 2 * PIECE, MAX_BYTES };
    static VolumeContextBlock Volume;
    static StreamContextBlock Stream;
    static FileContextBlock File;
    static FILE_OBJECT Object;
    static DEVICE_OBJECT Device;
    static SECTION_OBJECT_POINTERS Sections;
    static int Record, CacheMap, Disk;

    ExInitializeResourceLite(&Volume.MetadataResource);
    ExInitializeResourceLite(&Stream.MainResource);
    ExInitializeResourceLite(&Stream.PagingIoResource);
    Volume.DiskVolume = (PNtfsVolume)&Disk;
    Device.DeviceExtension = &Volume;
    File.StreamCB = &Stream;
    File.FileRec = (PNtfsFileRecord)&Record;
    File.RequestedType = TypeData;
    File.DesiredAccess = FILE_WRITE_DATA;
    Object.FsContext = &Stream;
    Object.FsContext2 = &File;
    Object.SectionObjectPointer = &Sections;
    Object.PrivateCacheMap = &CacheMap;
    WrittenFile = &File;
    WrittenVolume = &Volume;

    for (ULONG i = 0; i < 2 * SourceCount; i++)
    {
        SOURCE Source = i % SourceCount;

        PendingFilter = i < SourceCount ? 0 : FILE_NOTIFY_CHANGE_ATTRIBUTES;
        FailMap = 0;
        FailWrite = NEVER;
        PurgeResult = TRUE;
        HOST_CHECK(Write(&Device, &Object, Source, PIECE + SECTOR) == STATUS_INSUFFICIENT_RESOURCES);
        HOST_CHECK(Writes == 0 && DiskBytes == 0);
        CheckDropped("mapping", 0, PIECE + SECTOR);
    }

    for (SOURCE Source = 0; Source < SourceCount; Source++)
    {
        for (ULONG i = 0; i < RTL_NUMBER_OF(Lengths); i++)
        {
            ULONG Length = Lengths[i], Pieces = (Length + PIECE - 1) / PIECE;
            NTSTATUS Status;

            FailMap = FailWrite = NEVER;
            PurgeResult = TRUE;
            Status = Write(&Device, &Object, Source, Length);
            HOST_CHECK_MSG(NT_SUCCESS(Status), "source %u, %x bytes: %x", (unsigned)Source, (unsigned)Length, (unsigned)Status);
            HOST_CHECK(DiskBytes == Length && Writes == Pieces && Refreshes == 1 && Purges == 1 && Copies == 0);
            if (Source != LockedMdlCachedFile)
                HOST_CHECK_MSG(LargestMap <= PIECE, "source %u mapped %x bytes at once", (unsigned)Source, (unsigned)LargestMap);
            if (Pieces == 1)
                continue;

            for (ULONG At = 0; At < Pieces; At++)
            {
                FailMap = At;
                FailWrite = NEVER;
                HOST_CHECK(Write(&Device, &Object, Source, Length) == STATUS_INSUFFICIENT_RESOURCES);
                HOST_CHECK(Writes == At);
                CheckDropped("mapping", At, Length);

                FailMap = NEVER;
                FailWrite = At;
                HOST_CHECK(Write(&Device, &Object, Source, Length) == STATUS_DISK_FULL);
                HOST_CHECK(Writes == At + 1);
                CheckDropped("write", At, Length);
            }

            if (Source == LockedMdlCachedFile)
                continue;
            PurgeResult = FALSE;
            FailMap = FailWrite = NEVER;
            HOST_CHECK(Write(&Device, &Object, Source, Length) == STATUS_SUCCESS);
            HOST_CHECK(Copies == Pieces && Copied == Length);
            for (ULONG At = 0; At < Pieces; At++)
            {
                FailMap = Pieces + At;
                Status = Write(&Device, &Object, Source, Length);
                HOST_CHECK_MSG(Status == STATUS_INSUFFICIENT_RESOURCES, "piece %u of the cache was not updated: %x", (unsigned)At, (unsigned)Status);
                HOST_CHECK(DiskBytes == Length && Copies == At);
            }
        }
    }
    for (SOURCE Source = 0; Source < SourceCount; Source++)
        TestAppend(&Device, &Object, Source);
    return HOST_CHECK_DONE();
}
