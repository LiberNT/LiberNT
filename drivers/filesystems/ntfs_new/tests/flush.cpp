/*
 * PROJECT:     LiberNT NTFS tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Exercise file and volume flush dispatch with a recording storage backend
 * COPYRIGHT:   Copyright 2026 xor2003 <xor2003@users.noreply.github.com>
 */

#include <cstdio>
#include <cstdlib>
#include <string>
#include <ntfs_linux.h>

#define _NTFSPROCS_
#define _Function_class_(x)
#define NTAPI
#define IO_DISK_INCREMENT 1
#define STATUS_VOLUME_DISMOUNTED ((NTSTATUS)0xC000026E)
#define NTFS_METADATA_MOVE_RETRIES 2
#define max(a, b) ((a) > (b) ? (a) : (b))
#define min(a, b) ((a) < (b) ? (a) : (b))
#define PASSIVE_LEVEL 0
#define MAXULONGLONG (~(ULONGLONG)0)
#define ASSERT(Condition) do { if (!(Condition)) { std::fprintf(stderr, "assertion: %s\n", #Condition); std::abort(); } } while (0)

struct NtfsVolume {};
struct NtfsFileRecord {};
struct Rundown { bool Closed; int References; };
struct Volume
{
    ULONG BytesPerSector;
    PNtfsVolume DiskVolume;
    void *StorageDevice;
    BOOLEAN DeviceRemoved, Dismounted;
    Rundown FileWrites;
    ULONGLONG MetadataMoveGeneration;
};
using PVolumeContextBlock = Volume*;
struct File {
    PNtfsFileRecord FileRec;
    BOOLEAN IsVolumeOpen, VolumeUnlocked, RecordFlushArmed;
    LONG ArchivePending;
    ULONGLONG FlushedAllocation;
    AttributeType RequestedType;
    PWSTR RequestedStream;
};
using PFileContextBlock = File*;
struct FileObject { File *Context; void *SectionObjectPointer; };
using PFILE_OBJECT = FileObject*;
struct Stack { PFILE_OBJECT FileObject; };
using PIO_STACK_LOCATION = Stack*;
struct Device { Volume *DeviceExtension; };
using PDEVICE_OBJECT = Device*;
struct IO_STATUS_BLOCK { NTSTATUS Status; ULONG_PTR Information; };
struct Irp { Stack Current; IO_STATUS_BLOCK IoStatus; ULONG Completions; };
using PIRP = Irp*;

static NtfsVolume Disk;
static std::string Events, FailAt, RemoveAt;
static Volume *ActiveVolume;
static unsigned Checks;
static int Failures;
static LONGLONG FlushedOffset;
static ULONG FlushedLength;
static Attribute Stream;
static ULONGLONG Allocation = 1;
static ULONG RecordNumber = 64;
static UINT8 SectorsPerCluster = 8;
static NtfsRetrievalExtent Mapping;
static NTSTATUS MappingStatus;
static bool SparsePrefix;
static unsigned Moves, MediaMoves;
static File *Locked;
static Volume *MetadataOwner;
static ULONG Count;
static ULONGLONG Start;
static constexpr NTSTATUS IoError = (NTSTATUS)0xc0000185;

static NTSTATUS Record(const char *Event)
{
    if (!Events.empty())
        Events += " ";
    Events += Event;
    if (RemoveAt == "hold" && ActiveVolume->FileWrites.References != 1)
        ++Failures;
    if (RemoveAt == Event)
        ActiveVolume->DeviceRemoved = TRUE;
    return FailAt == Event ? IoError : STATUS_SUCCESS;
}

static Stack *IoGetCurrentIrpStackLocation(Irp *Request) { return &Request->Current; }
static File *NtfsGetFileContext(PFILE_OBJECT Object) { return Object->Context; }
static void IoCompleteRequest(Irp *Request, int)
{
    ++Request->Completions;
    if (ActiveVolume->FileWrites.References)
        ++Failures;
}
static bool ExAcquireRundownProtection(Rundown *Gate)
{
    if (Gate->Closed)
        return false;
    ++Gate->References;
    return true;
}
static void ExReleaseRundownProtection(Rundown *Gate) { --Gate->References; }
static int KeGetCurrentIrql() { return PASSIVE_LEVEL; }
static void KeEnterCriticalRegion() {}
static void KeLeaveCriticalRegion() {}
static void NtfsAcquireMetadata(Volume *V) { ASSERT(!MetadataOwner); MetadataOwner = V; }
static void NtfsReleaseMetadata(Volume *V) { ASSERT(MetadataOwner == V); MetadataOwner = nullptr; }
static File *NtfsGetMainResource(File *F) { return F; }
static void ExAcquireResourceExclusiveLite(File *F, BOOLEAN) { ASSERT(!Locked); Locked = F; }
static void ExReleaseResourceLite(File *F) { ASSERT(Locked == F); Locked = nullptr; }
static bool ExIsResourceAcquiredExclusiveLite(File *F) { return Locked == F; }
static void CcFlushCache(void*, PLARGE_INTEGER Offset, ULONG Length, IO_STATUS_BLOCK *Io)
{
    FlushedOffset = Offset ? Offset->QuadPart : -1;
    FlushedLength = Length;
    Io->Status = Record("pages");
}
static NTSTATUS NtfsPersistPendingSize(Volume*, File*, BOOLEAN) { return Record("size"); }
static LONG ReadAcquire(LONG *Value) { return *Value; }
static BOOLEAN ReadBooleanAcquire(BOOLEAN const volatile *Value) { return *Value; }
static NTSTATUS NtfsApplyPendingArchive(Volume*, File*) { return Record("archive"); }
static NTSTATUS NtfsFlushVolume(Volume*, BOOLEAN) { return Record("volume"); }
static void MoveMetadata(void *Storage, unsigned &Remaining)
{
    if (Remaining)
    {
        --Remaining;
        ++static_cast<Volume*>(Storage)->MetadataMoveGeneration;
    }
}

static NTSTATUS NtfsDiskFlushVolumeKm(void *Storage)
{
    ASSERT(!MetadataOwner);
    MoveMetadata(Storage, Moves);
    return Record("blocks");
}
static NTSTATUS NtfsDiskFlushMediaKm(void *Storage)
{
    ASSERT(!MetadataOwner);
    MoveMetadata(Storage, MediaMoves);
    return Record("media");
}
static NTSTATUS NtfsDiskFlushRangeKm(void *Device, ULONGLONG Offset, ULONG Length)
{
    ASSERT(!MetadataOwner);
    if (Offset == 4096 && Length == 1024)
    {
        MoveMetadata(Device, Moves);
        return Record("mft");
    }
    if (Offset == 200ULL * SectorsPerCluster * 512 && Length == (ULONG)SectorsPerCluster * 512)
        return Record("data");
    if (Offset == 202ULL * 4096 && Length == 4096)
        return Record("tail");
    if (Offset == 201 * 4096 && Length == 4096)
        return Record("second");
    if (Offset == 200 * 4096 && Length == 2 * 4096)
        return Record("both");
    return Record("unexpected-range");
}

#define NtfsFileRecordGetNumber TestFileRecordGetNumber
static ULONG NtfsFileRecordGetNumber(PNtfsFileRecord) { return RecordNumber; }

#define NtfsVolumeGetSectorsPerCluster TestVolumeGetSectorsPerCluster
#define NtfsFileRecordGetAllocationSignature TestFileRecordGetAllocationSignature
#define NtfsFileRecordGetAttribute TestFileRecordGetAttribute
#define NtfsFileRecordGetDiskRange TestFileRecordGetDiskRange
#define NtfsFileRecordQueryRetrievalPointers TestFileRecordQueryRetrievalPointers

static UINT8 NtfsVolumeGetSectorsPerCluster(PNtfsVolume) { return SectorsPerCluster; }
static ULONGLONG NtfsFileRecordGetAllocationSignature(PNtfsFileRecord) { return Allocation; }
static PAttribute NtfsFileRecordGetAttribute(PNtfsFileRecord, AttributeType, PWSTR) { return &Stream; }
static NTSTATUS NtfsFileRecordGetDiskRange(PNtfsFileRecord, PULONGLONG Offset, PULONG Length)
{
    *Offset = 4096;
    *Length = 1024;
    return STATUS_SUCCESS;
}
static NTSTATUS NtfsFileRecordQueryRetrievalPointers(PNtfsFileRecord, AttributeType, PWSTR, ULONGLONG Vcn,
                                                     PULONGLONG ReturnedStart, PNtfsRetrievalExtent Extent, PULONG ReturnedCount)
{
    Record("map");
    *ReturnedStart = Start;
    *Extent = Mapping;
    *ReturnedCount = Count;
    if (SparsePrefix)
    {
        *ReturnedStart = Vcn;
        Extent->NextVcn = Vcn + 1;
        Extent->Lcn = Vcn == 0 ? -1 : 200;
        return Vcn == 0 ? STATUS_BUFFER_OVERFLOW : STATUS_SUCCESS;
    }
    return MappingStatus;
}

#include "../flush.c"

static void Expect(File &F, const char *Label, const char *Expected, NTSTATUS ExpectedStatus = STATUS_SUCCESS,
                   const char *Failure = "", const char *Removal = "")
{
    Volume V = {512, &Disk, &V, FALSE, FALSE, {}, 0};
    Device D = {&V};
    FileObject Object = {&F, &F};
    Irp Request = {{&Object}, {STATUS_INVALID_PARAMETER, 123}, 0};
    Events.clear();
    FailAt = Failure;
    RemoveAt = Removal;
    ActiveVolume = &V;
    V.DeviceRemoved = RemoveAt == "before";
    V.Dismounted = RemoveAt == "dismounted";
    V.FileWrites.Closed = RemoveAt == "drain";
    NTSTATUS Status = NtfsFsdFlushBuffers(&D, &Request);
    ActiveVolume = nullptr;
    ASSERT(!Locked);
    ASSERT(!MetadataOwner);
    ++Checks;
    if (V.FileWrites.References || Status != ExpectedStatus || Request.IoStatus.Status != ExpectedStatus ||
        Request.IoStatus.Information != 0 || Request.Completions != 1 || Events != Expected)
    {
        std::fprintf(stderr, "%s: status=%08x completed=%u events=[%s], expected %08x [%s]\n",
                     Label, (unsigned)Status, (unsigned)Request.Completions, Events.c_str(),
                     (unsigned)ExpectedStatus, Expected);
        ++Failures;
    }
}

static void ExpectWriteThrough(File &F, ULONGLONG Offset, ULONG Length, const char *Expected,
                               NTSTATUS ExpectedStatus = STATUS_SUCCESS, const char *Failure = "",
                               const char *Removal = "")
{
    Volume V = {512, &Disk, &V, FALSE, FALSE, {}, 0};
    Events.clear();
    FailAt = Failure;
    RemoveAt = Removal;
    ActiveVolume = &V;
    V.DeviceRemoved = RemoveAt == "before";
    ExAcquireResourceExclusiveLite(&F, TRUE);
    NTSTATUS Status = NtfsCommitFileRange(&V, &F, Offset, Length);
    ExReleaseResourceLite(&F);
    ActiveVolume = nullptr;
    ASSERT(!MetadataOwner);
    ++Checks;
    if (Status != ExpectedStatus || Events != Expected)
    {
        std::fprintf(stderr, "write through at %llu, failure [%s]: got %08x [%s], expected %08x [%s]\n",
                     (unsigned long long)Offset, Failure, (unsigned)Status, Events.c_str(),
                     (unsigned)ExpectedStatus, Expected);
        ++Failures;
    }
}

static void ExpectRange(File &F, const char *Label, LONGLONG Offset, ULONG Length, const char *Expected,
                        NTSTATUS ExpectedStatus = STATUS_SUCCESS, const char *Failure = "")
{
    Volume V = {512, &Disk, &V, FALSE, FALSE, {}, 0};
    FileObject Object = {&F, &F};
    LARGE_INTEGER ByteOffset;
    ByteOffset.QuadPart = Offset;
    Events.clear();
    FailAt = Failure;
    NTSTATUS Status = NtfsFlushFileRange(&V, &F, &Object, &ByteOffset, Length);
    ASSERT(!Locked);
    ASSERT(!MetadataOwner);
    ++Checks;
    if (Status != ExpectedStatus || Events != Expected || FlushedOffset != Offset || FlushedLength != Length)
    {
        std::fprintf(stderr, "%s: status=%08x range=%lld+%u events=[%s], expected %08x [%s]\n",
                     Label, (unsigned)Status, (long long)FlushedOffset, (unsigned)FlushedLength, Events.c_str(),
                     (unsigned)ExpectedStatus, Expected);
        ++Failures;
    }
}

int main()
{
    NtfsFileRecord Record = {};
    File F = {&Record, FALSE, FALSE, FALSE, 0, 0, TypeData, nullptr};
    Stream.IsNonResident = TRUE;
    Stream.NonResident.AllocatedSize = 4096;
    Stream.NonResident.DataSize = 4096;
    Stream.NonResident.InitalizedDataSize = 4096;
    Mapping.NextVcn = 1;
    Count = 1;
    Mapping.Lcn = 200;
    Expect(F, "initial software flush failure", "pages size blocks", IoError, "blocks");
    Expect(F, "removal during initial flush", "pages size blocks", STATUS_VOLUME_DISMOUNTED, "", "blocks");
    Expect(F, "first file flush", "pages size blocks media");
    Expect(F, "stable allocation", "pages size map data mft media");
    ExpectWriteThrough(F, 0, 0, "");
    ExpectWriteThrough(F, ~0ULL, 1, "", STATUS_INVALID_PARAMETER);
    ExpectWriteThrough(F, 0, 512, "map data mft media");
    ExpectWriteThrough(F, 0, 512, "map data", IoError, "data");
    ExpectWriteThrough(F, 0, 512, "map data mft", IoError, "mft");
    ExpectWriteThrough(F, 0, 512, "map data mft media", IoError, "media");
    ExpectWriteThrough(F, 0, 512, "map data mft media");
    SectorsPerCluster = 128;
    Stream.NonResident.AllocatedSize = 65536;
    RecordNumber = 63;
    ExpectWriteThrough(F, 0, 512, "blocks media");
    RecordNumber = 64;
    ExpectWriteThrough(F, 0, 512, "map data mft media");
    SectorsPerCluster = 8;
    Stream.NonResident.AllocatedSize = 4096;
    MediaMoves = 1;
    ExpectWriteThrough(F, 0, 512, "map data mft media blocks media");
    MediaMoves = 2;
    ExpectWriteThrough(F, 0, 512, "map data mft media blocks media blocks media");
    MediaMoves = 3;
    ExpectWriteThrough(F, 0, 512, "map data mft media blocks media blocks media", STATUS_RETRY);
    MediaMoves = 0;
    ExpectWriteThrough(F, 0, 512, "blocks media");
    Moves = 2;
    ExpectWriteThrough(F, 0, 512, "map data mft media blocks media blocks media");
    Moves = 3;
    ExpectWriteThrough(F, 0, 512, "map data mft media blocks media blocks media", STATUS_RETRY);
    ExpectWriteThrough(F, 0, 512, "blocks media");
    Moves = 1;
    ExpectWriteThrough(F, 0, 512, "map data mft media blocks", IoError, "blocks");
    Moves = 0;
    ExpectWriteThrough(F, 0, 512, "blocks media");
    ExpectWriteThrough(F, 0, 512, "", STATUS_VOLUME_DISMOUNTED, "", "before");
    ExpectWriteThrough(F, 0, 512, "map data", STATUS_VOLUME_DISMOUNTED, "", "data");
    ExpectWriteThrough(F, 0, 512, "map data mft", STATUS_VOLUME_DISMOUNTED, "", "mft");
    Moves = 1;
    ExpectWriteThrough(F, 0, 512, "map data mft media", STATUS_VOLUME_DISMOUNTED, "", "media");
    Moves = 0;
    ExpectWriteThrough(F, 0, 512, "blocks media");
    MediaMoves = 1;
    Expect(F, "record moved during media flush", "pages size map data mft media blocks media");
    MediaMoves = 2;
    Expect(F, "record moved during two media flushes", "pages size map data mft media blocks media blocks media");
    MediaMoves = 3;
    Expect(F, "record moved during every media flush", "pages size map data mft media blocks media blocks media", STATUS_RETRY);
    MediaMoves = 0;
    Expect(F, "retry after moves during media flush", "pages size blocks media");
    Moves = 2;
    Expect(F, "record moved twice during flush", "pages size map data mft media blocks media blocks media");
    Moves = 3;
    Expect(F, "moves on every flush attempt", "pages size map data mft media blocks media blocks media", STATUS_RETRY);
    Expect(F, "retry after continued moves", "pages size blocks media");
    Moves = 1;
    Expect(F, "failed retry after record moved", "pages size map data mft media blocks", IoError, "blocks");
    Moves = 0;
    Expect(F, "retry after failed move drain", "pages size blocks media");
    Moves = 1;
    Expect(F, "media failure during move", "pages size map data mft media", IoError, "media");
    Moves = 0;
    Expect(F, "retry after media failure during move", "pages size blocks media");
    Moves = 1;
    Expect(F, "removal before a move retry", "pages size map data mft media", STATUS_VOLUME_DISMOUNTED, "", "media");
    Moves = 0;
    Expect(F, "flush after an abandoned retry", "pages size blocks media");
    Allocation++;
    Expect(F, "media failure after reallocation", "pages size blocks media", IoError, "media");
    Expect(F, "retry after reallocation", "pages size blocks media");
    Expect(F, "stable after successful retry", "pages size map data mft media");
    Expect(F, "flush holds write reference", "pages size map data mft media", STATUS_SUCCESS, "", "hold");
    Expect(F, "file after dismount", "", STATUS_VOLUME_DISMOUNTED, "", "dismounted");
    Expect(F, "file during drain", "", STATUS_VOLUME_DISMOUNTED, "", "drain");
    Expect(F, "removed file", "", STATUS_VOLUME_DISMOUNTED, "", "before");
    Expect(F, "removal during cache flush", "pages", STATUS_VOLUME_DISMOUNTED, "", "pages");
    Expect(F, "cache error during removal", "pages", IoError, "pages", "pages");
    Expect(F, "removal during size update", "pages size", STATUS_VOLUME_DISMOUNTED, "", "size");
    Expect(F, "removal during mapping", "pages size map", STATUS_VOLUME_DISMOUNTED, "", "map");
    Expect(F, "removal during data flush", "pages size map data", STATUS_VOLUME_DISMOUNTED, "", "data");
    Expect(F, "removal during record flush", "pages size map data mft", STATUS_VOLUME_DISMOUNTED, "", "mft");
    Expect(F, "storage failure", "pages size map data mft media", IoError, "media");
    Expect(F, "cache failure", "pages", IoError, "pages");
    Expect(F, "pending size failure", "pages size", IoError, "size");
    F.ArchivePending = TRUE;
    Expect(F, "pending archive attribute", "pages size archive map data mft media");
    Expect(F, "removal during archive update", "pages size archive", STATUS_VOLUME_DISMOUNTED, "", "archive");
    Expect(F, "archive attribute failure", "pages size archive", IoError, "archive");
    Expect(F, "pending size failure before the attribute", "pages size", IoError, "size");
    F.ArchivePending = FALSE;
    Expect(F, "data writeback failure", "pages size map data", IoError, "data");
    Expect(F, "record writeback failure", "pages size map data mft", IoError, "mft");
    MappingStatus = STATUS_FILE_CORRUPT_ERROR;
    Expect(F, "mapping failure", "pages size map", MappingStatus);
    ExpectWriteThrough(F, 0, 512, "map", MappingStatus);
    MappingStatus = STATUS_END_OF_FILE;
    Expect(F, "early end of nonresident mapping", "pages size map", STATUS_END_OF_FILE);
    MappingStatus = STATUS_BUFFER_OVERFLOW;
    Expect(F, "usable partial result", "pages size map data mft media");
    MappingStatus = STATUS_SUCCESS;
    Mapping.NextVcn = 0;
    Expect(F, "no forward progress", "pages size map", STATUS_FILE_CORRUPT_ERROR);
    Mapping.NextVcn = 1;
    Count = 0;
    Expect(F, "empty mapping result", "pages size map", STATUS_FILE_CORRUPT_ERROR);
    Count = 1;
    Start = 1;
    Expect(F, "gap before extent", "pages size map", STATUS_FILE_CORRUPT_ERROR);
    Start = 0;
    Mapping.Lcn = -1;
    Expect(F, "sparse hole", "pages size map mft media");
    Mapping.Lcn = 200;
    Mapping.NextVcn = 3;
    Stream.NonResident.AllocatedSize = 12288;
    Stream.NonResident.DataSize = 12288;
    Allocation++;
    ExpectWriteThrough(F, 0, 512, "blocks media", IoError, "media");
    ExpectWriteThrough(F, 0, 512, "blocks media");
    Stream.NonResident.InitalizedDataSize = 8704;
    ExpectWriteThrough(F, 8192, 512, "blocks media");
    ExpectWriteThrough(F, 8192, 512, "blocks", IoError, "blocks");
    Stream.NonResident.InitalizedDataSize = 12288;
    ExpectWriteThrough(F, 8192, 512, "blocks media");
    ExpectWriteThrough(F, 8192, 512, "map tail mft media");
    Stream.NonResident.InitalizedDataSize = 8192;
    Stream.NonResident.DataSize = 8192;
    Stream.NonResident.AllocatedSize = 8192;
    Mapping.NextVcn = 2;
    ExpectRange(F, "first cluster", 0, 4096, "pages size map data mft media");
    ExpectRange(F, "one byte of the second cluster", 8191, 1, "pages size map second mft media");
    ExpectRange(F, "bytes on both sides of a cluster boundary", 4095, 2, "pages size map both mft media");
    ExpectRange(F, "range that ends past the allocation", 4096, 0xffffffff, "pages size map second mft media");
    ExpectRange(F, "range past the allocation", 8192, 1, "pages size mft media");
    ExpectRange(F, "range cache failure", 0, 1, "pages", IoError, "pages");
    ExpectRange(F, "range size failure", 0, 1, "pages size", IoError, "size");
    ExpectRange(F, "range data failure", 4096, 1, "pages size map second", IoError, "second");
    ExpectRange(F, "range record failure", 0, 1, "pages size map data mft", IoError, "mft");
    ExpectRange(F, "range media failure", 0, 1, "pages size map data mft media", STATUS_SUCCESS, "media");
    Moves = 1;
    ExpectRange(F, "record moved during a range flush", 0, 1, "pages size map data mft media blocks media");
    Moves = 1;
    Expect(F, "record moved while two clusters are flushed", "pages size map both mft media blocks media");
    Moves = 3;
    ExpectRange(F, "moves on every range flush attempt", 0, 1, "pages size map data mft media blocks media blocks media", STATUS_RETRY);
    ExpectRange(F, "range after continued moves", 0, 1, "pages size blocks media");
    Moves = 1;
    ExpectRange(F, "media refused while a record moves", 0, 1, "pages size map data mft media blocks media", STATUS_SUCCESS, "media");
    Moves = 0;
    ExpectRange(F, "range after a refused media flush", 0, 1, "pages size map data mft media");
    Stream.Flags = ATTR_COMPRESSED;
    ExpectRange(F, "compressed data lies at the start of its unit", 4096, 1, "pages size map both mft media");
    Stream.Flags = 0;
    Mapping.NextVcn = 1;
    Stream.NonResident.CompressedDataSize = 4096;
    Stream.Flags = ATTR_SPARSE;
    SparsePrefix = true;
    Expect(F, "allocated data beyond sparse prefix", "pages size map map data mft media");
    ExpectWriteThrough(F, 4096, 512, "blocks media");
    SparsePrefix = false;
    Stream = {};
    Stream.IsNonResident = FALSE;
    Stream.Resident.DataLength = 8;
    MappingStatus = STATUS_END_OF_FILE;
    Expect(F, "resident stream", "pages size mft media");
    ExpectWriteThrough(F, 0, 8, "blocks media");
    Allocation++;
    ExpectWriteThrough(F, 0, 8, "blocks", IoError, "blocks");
    ExpectWriteThrough(F, 0, 8, "blocks media");
    ExpectWriteThrough(F, 0, 8, "blocks media");
    ExpectRange(F, "range of a resident stream", 0, 1, "pages size mft media");
    RecordNumber = 3;
    Expect(F, "last of four mirrored records", "pages size blocks media");
    RecordNumber = 4;
    Expect(F, "first unmirrored record", "pages size mft media");
    SectorsPerCluster = 128;
    RecordNumber = 63;
    Expect(F, "last mirrored record in a large cluster", "pages size blocks media");
    RecordNumber = 64;
    Expect(F, "first unmirrored record after a large cluster", "pages size mft media");
    F.IsVolumeOpen = TRUE;
    Expect(F, "removed volume", "", STATUS_VOLUME_DISMOUNTED, "", "before");
    Expect(F, "removal during volume flush", "volume", STATUS_VOLUME_DISMOUNTED, "", "volume");
    Expect(F, "volume flush", "volume media");
    Expect(F, "raw volume after dismount", "volume media", STATUS_SUCCESS, "", "dismounted");
    Expect(F, "raw volume after drain", "volume media", STATUS_SUCCESS, "", "drain");
    Expect(F, "volume writeback failure", "volume", IoError, "volume");
    Expect(F, "volume media failure", "volume media", IoError, "media");
    F.VolumeUnlocked = TRUE;
    Expect(F, "unlocked volume", "", STATUS_VOLUME_DISMOUNTED);
    std::printf("%u checks, %d failures\n", Checks, Failures);
    return Failures ? EXIT_FAILURE : EXIT_SUCCESS;
}
