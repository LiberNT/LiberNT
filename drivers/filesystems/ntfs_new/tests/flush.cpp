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
#define ASSERT(Condition) do { if (!(Condition)) std::abort(); } while (0)
#define _Function_class_(x)
#define NTAPI
#define IO_DISK_INCREMENT 1
#define max(a, b) ((a) > (b) ? (a) : (b))
#define min(a, b) ((a) < (b) ? (a) : (b))

struct NtfsVolume {};
struct NtfsFileRecord {};
struct Volume
{
    ULONG BytesPerSector;
    PNtfsVolume DiskVolume;
    void *StorageDevice;
    ULONGLONG MetadataMoveGeneration;
};
using PVolumeContextBlock = Volume*;
struct File {
    PNtfsFileRecord FileRec;
    BOOLEAN IsVolumeOpen, RecordFlushArmed;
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
static std::string Events, FailAt;
static unsigned Checks;
static int Failures;
static Attribute Stream;
static ULONGLONG Allocation = 1;
static ULONG RecordNumber = 64;
static UINT8 SectorsPerCluster = 8;
static NtfsRetrievalExtent Mapping;
static NTSTATUS MappingStatus;
static bool SparsePrefix;
static unsigned Moves;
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
    return FailAt == Event ? IoError : STATUS_SUCCESS;
}

static Stack *IoGetCurrentIrpStackLocation(Irp *Request) { return &Request->Current; }
static File *NtfsGetFileContext(PFILE_OBJECT Object) { return Object->Context; }
static void IoCompleteRequest(Irp *Request, int) { ++Request->Completions; }
static void KeEnterCriticalRegion() {}
static void KeLeaveCriticalRegion() {}
static void NtfsAcquireMetadata(Volume *V) { ASSERT(!MetadataOwner); MetadataOwner = V; }
static void NtfsReleaseMetadata(Volume *V) { ASSERT(MetadataOwner == V); MetadataOwner = nullptr; }
static File *NtfsGetMainResource(File *F) { return F; }
static void ExAcquireResourceExclusiveLite(File *F, BOOLEAN) { ASSERT(!Locked); Locked = F; }
static void ExReleaseResourceLite(File *F) { ASSERT(Locked == F); Locked = nullptr; }
static bool ExIsResourceAcquiredExclusiveLite(File *F) { return Locked == F; }
static void CcFlushCache(void*, void*, ULONG, IO_STATUS_BLOCK *Io) { Io->Status = Record("pages"); }
static NTSTATUS NtfsPersistPendingSize(Volume*, File*, BOOLEAN) { return Record("size"); }
static LONG ReadAcquire(LONG *Value) { return *Value; }
static NTSTATUS NtfsApplyPendingArchive(Volume*, File*) { return Record("archive"); }
static NTSTATUS NtfsFlushVolume(Volume*, BOOLEAN) { return Record("volume"); }
static void MoveMetadata(void *Storage)
{
    if (Moves)
    {
        --Moves;
        ++static_cast<Volume*>(Storage)->MetadataMoveGeneration;
    }
}

static NTSTATUS NtfsDiskFlushVolumeKm(void *Storage)
{
    ASSERT(!MetadataOwner);
    MoveMetadata(Storage);
    return Record("blocks");
}
static NTSTATUS NtfsDiskFlushMediaKm(void*) { ASSERT(!MetadataOwner); return Record("media"); }
static NTSTATUS NtfsDiskFlushRangeKm(void *Device, ULONGLONG Offset, ULONG Length)
{
    ASSERT(!MetadataOwner);
    if (Offset == 4096 && Length == 1024)
    {
        MoveMetadata(Device);
        return Record("mft");
    }
    if (Offset == 200ULL * SectorsPerCluster * 512 && Length == (ULONG)SectorsPerCluster * 512)
        return Record("data");
    if (Offset == 202ULL * 4096 && Length == 4096)
        return Record("tail");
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
                   const char *Failure = "")
{
    Volume V = {512, &Disk, &V, 0};
    Device D = {&V};
    FileObject Object = {&F, &F};
    Irp Request = {{&Object}, {STATUS_INVALID_PARAMETER, 123}, 0};
    Events.clear();
    FailAt = Failure;
    NTSTATUS Status = NtfsFsdFlushBuffers(&D, &Request);
    ASSERT(!Locked);
    ASSERT(!MetadataOwner);
    ++Checks;
    if (Status != ExpectedStatus || Request.IoStatus.Status != ExpectedStatus ||
        Request.IoStatus.Information != 0 || Request.Completions != 1 || Events != Expected)
    {
        std::fprintf(stderr, "%s: status=%08x completed=%u events=[%s], expected %08x [%s]\n",
                     Label, (unsigned)Status, (unsigned)Request.Completions, Events.c_str(),
                     (unsigned)ExpectedStatus, Expected);
        ++Failures;
    }
}

static void ExpectWriteThrough(File &F, ULONGLONG Offset, ULONG Length, const char *Expected,
                               NTSTATUS ExpectedStatus = STATUS_SUCCESS, const char *Failure = "")
{
    Volume V = {512, &Disk, &V, 0};
    Events.clear();
    FailAt = Failure;
    ExAcquireResourceExclusiveLite(&F, TRUE);
    NTSTATUS Status = NtfsCommitFileRange(&V, &F, Offset, Length);
    ExReleaseResourceLite(&F);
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

int main()
{
    NtfsFileRecord Record = {};
    File F = {&Record, FALSE, FALSE, 0, 0, TypeData, nullptr};
    Stream.IsNonResident = TRUE;
    Stream.NonResident.AllocatedSize = 4096;
    Stream.NonResident.DataSize = 4096;
    Stream.NonResident.InitalizedDataSize = 4096;
    Mapping.NextVcn = 1;
    Count = 1;
    Mapping.Lcn = 200;
    Expect(F, "initial software flush failure", "pages size blocks", IoError, "blocks");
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
    Moves = 2;
    ExpectWriteThrough(F, 0, 512, "map data mft media blocks media blocks media");
    Moves = 3;
    ExpectWriteThrough(F, 0, 512, "map data mft media blocks media blocks media", STATUS_RETRY);
    ExpectWriteThrough(F, 0, 512, "blocks media");
    Moves = 1;
    ExpectWriteThrough(F, 0, 512, "map data mft media blocks", IoError, "blocks");
    Moves = 0;
    ExpectWriteThrough(F, 0, 512, "blocks media");
    Expect(F, "storage failure", "pages size map data mft media", IoError, "media");
    Expect(F, "cache failure", "pages", IoError, "pages");
    Expect(F, "pending size failure", "pages size", IoError, "size");
    F.ArchivePending = TRUE;
    Expect(F, "pending archive attribute", "pages size archive map data mft media");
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
    Expect(F, "volume flush", "volume media");
    Expect(F, "volume writeback failure", "volume", IoError, "volume");
    Expect(F, "volume media failure", "volume media", IoError, "media");
    std::printf("%u checks, %d failures\n", Checks, Failures);
    return Failures ? EXIT_FAILURE : EXIT_SUCCESS;
}
