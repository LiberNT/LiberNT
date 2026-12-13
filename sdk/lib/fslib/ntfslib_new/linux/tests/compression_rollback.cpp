/*
 * PROJECT:     LiberNT NTFS tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check on-disk allocation when changing compression fails
 * COPYRIGHT:   Copyright 2026 xor2003 <1642627+xor2003@users.noreply.github.com>
 */

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>
#include <ntfs_linux.h>

static ULONG RecordNumber;
static unsigned RecordWrites;
static bool Inject, FailRecovery, RecoveryWritePersists;
static bool CountOnly;
static long TargetRecord = -1;
static ULONG SeenRecords[64];
static unsigned SeenWrites[64];
static unsigned SeenCount;

static unsigned NoteRecordWrite(ULONG Record)
{
    for (unsigned Index = 0; Index < SeenCount; ++Index)
    {
        if (SeenRecords[Index] == Record)
            return ++SeenWrites[Index];
    }
    if (SeenCount < sizeof(SeenRecords) / sizeof(SeenRecords[0]))
    {
        SeenRecords[SeenCount] = Record;
        SeenWrites[SeenCount] = 1;
        ++SeenCount;
        return 1;
    }
    return 0;
}

static void Check(bool Condition, const char *Message)
{
    if (!Condition)
    {
        std::fprintf(stderr, "%s (target record writes: %u)\n", Message, RecordWrites);
        std::exit(1);
    }
}

extern "C" NTFS_WRITE_VOLUME_ROUTINE __real_NtfsWriteVolumeContext;
extern "C" NTSTATUS __wrap_NtfsWriteVolumeContext(void *Context, ULONG Sector, ULONGLONG Position,
                                                  ULONG Length, PUCHAR Data)
{
    if ((Inject || CountOnly) && Length >= sizeof(FileRecordHeader) && !std::memcmp(Data, "FILE", 4))
    {
        FileRecordHeader Header;
        std::memcpy(&Header, Data, sizeof(Header));
        /* A write belongs to the payload file when it hits the base record or an
           extension record whose base reference points at it (low 48 bits of the
           file reference carry the record number). */
        const bool IsBase = Header.MFTRecordNumber == RecordNumber;
        const bool IsExtension = (Header.BaseFileRecord & 0xFFFFFFFFFFFFULL) == RecordNumber &&
                                 Header.MFTRecordNumber != RecordNumber;
        if (IsBase || IsExtension)
        {
            const unsigned Ordinal = NoteRecordWrite(Header.MFTRecordNumber);
            if (CountOnly)
                return __real_NtfsWriteVolumeContext(Context, Sector, Position, Length, Data);
            if (TargetRecord < 0 || (long)Header.MFTRecordNumber == TargetRecord)
            {
                ++RecordWrites;
                if (Ordinal == 1)
                {
                    // The backend writes the record, then reports a completion error.
                    Check(NT_SUCCESS(__real_NtfsWriteVolumeContext(Context, Sector, Position, Length, Data)),
                          "write before ambiguous completion");
                    return STATUS_INVALID_DEVICE_STATE;
                }
                if (FailRecovery)
                {
                    if (RecoveryWritePersists)
                    {
                        Check(NT_SUCCESS(__real_NtfsWriteVolumeContext(Context, Sector, Position, Length, Data)),
                              "write before ambiguous recovery completion");
                    }
                    return STATUS_ACCESS_DENIED;
                }
            }
        }
    }
    return __real_NtfsWriteVolumeContext(Context, Sector, Position, Length, Data);
}

static PNtfsVolume Open(PNtfsFileRecord *File, const char *Image)
{
    ULONG Sector;
    PNtfsVolume Volume;
    WCHAR Path[] = L"\\payload";
    Check(NT_SUCCESS(NtfsDiskInitializeLinuxWritable(Image, &Sector)), "open image");
    NtfsSetReadOnlyMode(FALSE);
    Check(NT_SUCCESS(NtfsProbePartitionAndOpenVolume(Sector, &Volume)), "mount image");
    Check(NT_SUCCESS(NtfsMasterFileTableGetFileRecordFromQuery(NtfsVolumeGetMft(Volume), Path, File)), "open file");
    return Volume;
}

static void Close(PNtfsVolume Volume, PNtfsFileRecord File)
{
    NtfsFileRecordDestroy(File);
    NtfsVolumeDestroy(Volume);
    NtfsDiskCloseLinux();
}

static LONGLONG FreeClusters(PNtfsVolume Volume)
{
    LARGE_INTEGER Count;
    Check(NT_SUCCESS(NtfsVolumeGetFreeClusters(Volume, &Count)), "read allocation bitmap");
    return Count.QuadPart;
}

struct AllocationRun
{
    ULONGLONG StartVcn;
    ULONGLONG EndVcn;
    ULONGLONG Lcn;
};

static void ReadAllocationBitmap(PNtfsVolume Volume, UCHAR Bitmap[1024])
{
    ULONG BitmapLength = 1024;
    ULONGLONG Start, Size;
    std::memset(Bitmap, 0, 1024);
    Check(NT_SUCCESS(NtfsVolumeReadBitmap(Volume, 0, &Start, &Size, Bitmap, &BitmapLength)) &&
          Start == 0 && Size <= 1024 * 8 && BitmapLength == (Size + 7) / 8,
          "read complete fixture allocation bitmap");
}

static std::vector<AllocationRun> AllocatedRuns(PNtfsFileRecord File)
{
    NtfsRetrievalExtent Extents[1024];
    ULONG Count = sizeof(Extents) / sizeof(Extents[0]);
    ULONGLONG Vcn;
    std::vector<AllocationRun> Runs;
    Check(NT_SUCCESS(NtfsFileRecordQueryRetrievalPointers(File, TypeData, nullptr, 0, &Vcn, Extents, &Count)),
          "get retrieval pointers");
    for (ULONG Index = 0; Index < Count; ++Index)
    {
        if (Extents[Index].Lcn >= 0)
        {
            Runs.push_back({Vcn, Extents[Index].NextVcn, (ULONGLONG)Extents[Index].Lcn});
        }
        Vcn = Extents[Index].NextVcn;
    }
    return Runs;
}

static void SetAllocationRunBits(UCHAR Bitmap[1024],
                                 const std::vector<AllocationRun> &Runs,
                                 bool Allocated)
{
    for (const AllocationRun &Run : Runs)
    {
        for (ULONGLONG Vcn = Run.StartVcn; Vcn < Run.EndVcn; ++Vcn)
        {
            const ULONGLONG Lcn = Run.Lcn + Vcn - Run.StartVcn;
            Check(Lcn < 1024 * 8, "fixture allocation exceeds bitmap");
            if (Allocated)
                Bitmap[Lcn / 8] |= 1 << (Lcn % 8);
            else
                Bitmap[Lcn / 8] &= ~(1 << (Lcn % 8));
        }
    }
}

static void CheckAllocatedExtents(PNtfsVolume Volume, PNtfsFileRecord File)
{
    UCHAR Bitmap[1024];
    ReadAllocationBitmap(Volume, Bitmap);
    NtfsRetrievalExtent Extents[1024];
    ULONG Count = sizeof(Extents) / sizeof(Extents[0]);
    ULONGLONG Vcn;
    Check(NT_SUCCESS(NtfsFileRecordQueryRetrievalPointers(File, TypeData, nullptr, 0, &Vcn, Extents, &Count)),
          "get reopened retrieval pointers");
    for (ULONG Index = 0; Index < Count; ++Index)
    {
        const NtfsRetrievalExtent &Extent = Extents[Index];
        if (Extent.Lcn >= 0)
        {
            for (ULONGLONG Offset = 0; Offset < Extent.NextVcn - Vcn; ++Offset)
            {
                const ULONGLONG Lcn = Extent.Lcn + Offset;
                Check(Lcn < 1024 * 8 && (Bitmap[Lcn / 8] & (1 << (Lcn % 8))),
                      "a referenced cluster is marked free");
            }
        }
        Vcn = Extent.NextVcn;
    }
}

static NtfsDirectoryEntry PayloadIndexEntry(PNtfsVolume Volume)
{
    WCHAR RootPath[] = L"\\";
    PNtfsFileRecord Root;
    Check(NT_SUCCESS(NtfsMasterFileTableGetFileRecordFromQuery(NtfsVolumeGetMft(Volume), RootPath, &Root)),
          "open root directory");
    PNtfsDirectory Directory = NtfsDirectoryCreate(Volume);
    Check(Directory && NT_SUCCESS(NtfsDirectoryLoadDirectory(Directory, Root)), "open directory index");
    NtfsDirectoryEntry Entry;
    BOOLEAN Restart = TRUE;
    do
    {
        Check(NT_SUCCESS(NtfsDirectoryReadNext(Directory, Restart, &Entry)), "look up payload in directory index");
        Restart = FALSE;
    } while (Entry.NameLength != 7 || std::memcmp(Entry.Name, L"payload", 7 * sizeof(WCHAR)));
    NtfsDirectoryDestroy(Directory);
    NtfsFileRecordDestroy(Root);
    return Entry;
}

static unsigned WritesToRecord(ULONG Record)
{
    for (unsigned Index = 0; Index < SeenCount; ++Index)
        if (SeenRecords[Index] == Record)
            return SeenWrites[Index];
    return 0;
}

int main(int argc, char **argv)
{
    Check(argc >= 4, "expected an image, recovery mode and operation");
    const bool Rewrite = !std::strcmp(argv[3], "rewrite");
    CountOnly = !std::strcmp(argv[2], "count");
    RecoveryWritePersists = !std::strcmp(argv[2], "uncertain-written");
    FailRecovery = !std::strcmp(argv[2], "uncertain") || RecoveryWritePersists;
    Check(!RecoveryWritePersists || !Rewrite, "persistent recovery injection requires a compression change");
    if (argc >= 5)
        TargetRecord = std::strtol(argv[4], nullptr, 10);
    PNtfsFileRecord File;
    PNtfsVolume Volume = Open(&File, argv[1]);
    BOOLEAN OriginallyCompressed;
    Check(NT_SUCCESS(NtfsFileRecordGetCompression(File, nullptr, &OriginallyCompressed)), "initial compression flag");
    PAttribute InitialAttr = NtfsFileRecordGetAttribute(File, TypeData, nullptr);
    Check(InitialAttr && InitialAttr->IsNonResident, "initial file allocation");
    const ULONGLONG OriginalPhysicalSize = OriginallyCompressed
        ? InitialAttr->NonResident.CompressedDataSize
        : InitialAttr->NonResident.AllocatedSize;
    NtfsVolumeInformation VolumeInformation;
    Check(NT_SUCCESS(NtfsVolumeQueryInformation(Volume, &VolumeInformation)), "query volume geometry");
    Check(VolumeInformation.BytesPerCluster != 0 &&
          !(OriginalPhysicalSize % VolumeInformation.BytesPerCluster),
          "initial allocation is cluster-aligned");
    if (TargetRecord >= 0)
    {
        ULONGLONG BaseOffset, AttributeOffset;
        ULONG RangeLength;
        Check(NT_SUCCESS(NtfsFileRecordGetDiskRange(File, &BaseOffset, &RangeLength)) &&
              NT_SUCCESS(NtfsGetAttributeRecordRange(File, InitialAttr, &AttributeOffset, &RangeLength)) &&
              AttributeOffset != BaseOffset &&
              InitialAttr->NonResident.FirstVCN == 0 &&
              (InitialAttr->NonResident.LastVCN + 1) * VolumeInformation.BytesPerCluster ==
                  InitialAttr->NonResident.AllocatedSize,
              "keep the complete stream in one extension record");
    }
    const LONGLONG Before = FreeClusters(Volume);
    UCHAR BeforeBitmap[1024];
    ReadAllocationBitmap(Volume, BeforeBitmap);
    const std::vector<AllocationRun> InitialRuns = AllocatedRuns(File);
    const NtfsDirectoryEntry Initial = PayloadIndexEntry(Volume);
    RecordNumber = NtfsFileRecordGetHeader(File)->MFTRecordNumber;
    Inject = !CountOnly;
    NTSTATUS Status;
    if (Rewrite)
    {
        Check(OriginallyCompressed, "rewrite requires a compressed fixture");
        std::vector<UCHAR> Block(128 * 1024, 'y');
        ULONG Length = Block.size();
        LARGE_INTEGER Offset = {};
        Status = NtfsFileRecordWriteFileData(File, TypeData, nullptr, Block.data(), &Length, &Offset);
    }
    else
    {
        Status = NtfsFileRecordSetCompression(File, nullptr, !OriginallyCompressed);
    }
    Inject = false;
    Close(Volume, File);

    if (CountOnly)
    {
        for (unsigned Index = 0; Index < SeenCount; ++Index)
            std::printf("record %lu writes %u\n", (unsigned long)SeenRecords[Index], SeenWrites[Index]);
        std::printf("total-records %u\n", SeenCount);
        return 0;
    }

    Volume = Open(&File, argv[1]);
    BOOLEAN Compressed;
    Check(NT_SUCCESS(NtfsFileRecordGetCompression(File, nullptr, &Compressed)), "read compression flag");
    PAttribute Attr = NtfsFileRecordGetAttribute(File, TypeData, nullptr);
    Check(Attr && Attr->IsNonResident, "read file allocation");
    NtfsFileBasicInformation Basic;
    Check(NT_SUCCESS(NtfsFileRecordGetBasicInformation(File, &Basic)), "read basic information");
    Check(!(Basic.FileAttributes & FILE_PERM_COMPRESSED) == !Compressed,
          "base and stream compression states agree");
    CheckAllocatedExtents(Volume, File);
    UCHAR FinalBitmap[1024];
    ReadAllocationBitmap(Volume, FinalBitmap);
    const std::vector<AllocationRun> FinalRuns = AllocatedRuns(File);
    if (FailRecovery)
    {
        LONGLONG Size = Compressed ? Attr->NonResident.CompressedDataSize : Attr->NonResident.AllocatedSize;
        Check(Size > 0 && !(Size % VolumeInformation.BytesPerCluster),
              "final allocation is cluster-aligned");
        const LONGLONG FinalFree = FreeClusters(Volume);
        const NtfsDirectoryEntry Final = PayloadIndexEntry(Volume);
        if (RecoveryWritePersists)
        {
            Check(Compressed == OriginallyCompressed && Size == (LONGLONG)OriginalPhysicalSize,
                  "persistent recovery restores the original mapping");
            Check(FinalFree == Before &&
                  !std::memcmp(BeforeBitmap, FinalBitmap, sizeof(BeforeBitmap)),
                  "persistent recovery restores the exact allocation bitmap");
            Check(Final.FileAttributes == Initial.FileAttributes &&
                  Final.EndOfFile == Initial.EndOfFile &&
                  Final.AllocationSize == Initial.AllocationSize,
                  "persistent recovery restores parent index flags and sizes");
        }
        else
        {
            Check(Compressed == (Rewrite || !OriginallyCompressed), "failed recovery leaves the published mapping");
            if (TargetRecord >= 0 && !Rewrite)
            {
                Check(FinalFree == Before +
                          (LONGLONG)(OriginalPhysicalSize / VolumeInformation.BytesPerCluster) -
                          Size / VolumeInformation.BytesPerCluster,
                      "release the superseded compression allocation");
            }
            else
            {
                Check(FinalFree == Before - Size / VolumeInformation.BytesPerCluster,
                      "keep every newly referenced cluster allocated");
            }
            if (!Rewrite)
            {
                UCHAR ExpectedBitmap[1024];
                std::memcpy(ExpectedBitmap, BeforeBitmap, sizeof(ExpectedBitmap));
                if (TargetRecord >= 0)
                    SetAllocationRunBits(ExpectedBitmap, InitialRuns, false);
                SetAllocationRunBits(ExpectedBitmap, FinalRuns, true);
                Check(!std::memcmp(ExpectedBitmap, FinalBitmap, sizeof(ExpectedBitmap)),
                      "change only the expected allocation bitmap bits");
            }
            Check(!(Final.FileAttributes & FILE_PERM_COMPRESSED) == !Compressed &&
                  Final.EndOfFile == Initial.EndOfFile && Final.AllocationSize == (UINT64)Size,
                  "keep parent index flags and sizes consistent");
        }
        Check(Status == STATUS_ACCESS_DENIED, "report recovery failure");
    }
    else
    {
        Check(Compressed == OriginallyCompressed, "restore the original mapping after an ambiguous completion");
        const NtfsDirectoryEntry Final = PayloadIndexEntry(Volume);
        Check(Final.FileAttributes == Initial.FileAttributes && Final.EndOfFile == Initial.EndOfFile &&
              Final.AllocationSize == Initial.AllocationSize, "restore parent index flags and sizes");
        Check(FreeClusters(Volume) == Before &&
              !std::memcmp(BeforeBitmap, FinalBitmap, sizeof(BeforeBitmap)),
              "restore the exact allocation bitmap");
        Check(Status == STATUS_INVALID_DEVICE_STATE, "report original failure");
    }
    if (TargetRecord >= 0)
        Check(WritesToRecord((ULONG)TargetRecord) >= 2, "attempt durable recovery at the target record");
    else
        Check(RecordWrites == 2, "attempt durable recovery");
    Close(Volume, File);
    return 0;
}
