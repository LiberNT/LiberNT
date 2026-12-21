/*
 * PROJECT:     LiberNT NTFS tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     A failed post-commit cluster release must not fail the committed operation
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>
#include <ntfs_linux.h>

#define VICTIM_SIZE (256 * 1024)
#define VICTIM_KEPT (64 * 1024)
#define STREAM_SIZE (128 * 1024)
#define BITMAP_SHADOW_BYTES 8192

static PNtfsVolume Volume;
static bool Inject;
static bool Armed;
static ULONG FailedReleaseWrites;
static ULONG ReleaseWritesSeen;
static ULONG AllocWritesSeen;
static ULONG OtherBitmapWrites;
static ULONGLONG ExtentStart[16];
static ULONGLONG ExtentEnd[16];
static ULONGLONG ExtentBase[16];
static unsigned ExtentCount;
static ULONGLONG ClusterBytes;
static UCHAR Shadow[BITMAP_SHADOW_BYTES];
static ULONG ShadowBytes;

static void
Check(bool Condition, const char* Message)
{
    if (!Condition)
    {
        std::fprintf(stderr, "release_status: %s\n", Message);
        std::exit(1);
    }
}

static bool
BitmapPosition(ULONGLONG Position, ULONGLONG* Index)
{
    for (unsigned i = 0; i < ExtentCount; ++i)
    {
        if (Position >= ExtentStart[i] && Position < ExtentEnd[i])
        {
            *Index = ExtentBase[i] + (Position - ExtentStart[i]);
            return true;
        }
    }
    return false;
}

extern "C" NTSTATUS __real_NtfsWriteVolumeContext(void*, ULONG, ULONGLONG, ULONG, PUCHAR);
extern "C" NTSTATUS
__wrap_NtfsWriteVolumeContext(void* Context, ULONG Sector, ULONGLONG Position, ULONG Length, PUCHAR Data)
{
    /*
     * Bitmap writes are classified bit by bit against the shadow copy: a write
     * that only clears allocation bits is a cluster release, one that sets any
     * bit is an allocation. The injected fault fails the first release write
     * once; every later write, including the rollback restore, passes.
     */
    if (Armed && ShadowBytes)
    {
        ULONGLONG FirstIndex = 0;
        if (BitmapPosition(Position, &FirstIndex))
        {
            UCHAR SetBits = 0;
            UCHAR ClearBits = 0;
            for (ULONG i = 0; i < Length; ++i)
            {
                ULONGLONG Index;
                if (!BitmapPosition(Position + i, &Index) || Index >= ShadowBytes)
                    continue;
                SetBits |= Data[i] & ~Shadow[Index];
                ClearBits |= Shadow[Index] & ~Data[i];
            }
            if (ClearBits && !SetBits)
            {
                ++ReleaseWritesSeen;
                if (Inject && !FailedReleaseWrites)
                {
                    ++FailedReleaseWrites;
                    return STATUS_INVALID_DEVICE_STATE;
                }
            }
            else if (SetBits)
            {
                ++AllocWritesSeen;
            }
            else
            {
                ++OtherBitmapWrites;
            }
            NTSTATUS Status = __real_NtfsWriteVolumeContext(Context, Sector, Position, Length, Data);
            if (NT_SUCCESS(Status))
            {
                for (ULONG i = 0; i < Length; ++i)
                {
                    ULONGLONG Index;
                    if (BitmapPosition(Position + i, &Index) && Index < ShadowBytes)
                        Shadow[Index] = Data[i];
                }
            }
            return Status;
        }
    }
    return __real_NtfsWriteVolumeContext(Context, Sector, Position, Length, Data);
}

static void
Mount(const char* Image)
{
    ULONG Sector;

    Check(NT_SUCCESS(NtfsDiskInitializeLinuxWritable(Image, &Sector)), "open backing device");
    NtfsSetReadOnlyMode(FALSE);
    Check(NT_SUCCESS(NtfsProbePartitionAndOpenVolume(Sector, &Volume)), "mount volume");
}

static void
Unmount()
{
    NtfsVolumeDestroy(Volume);
    NtfsDiskCloseLinux();
}

static PNtfsFileRecord
Lookup(const WCHAR* Path)
{
    PNtfsFileRecord Record = nullptr;

    Check(NT_SUCCESS(NtfsMasterFileTableGetFileRecordFromQuery(NtfsVolumeGetMft(Volume),
                                                               const_cast<PWCHAR>(Path), &Record)),
          "look up file");
    return Record;
}

/* Pseudo-random data does not compress, so every compression unit allocates
   physical clusters and the operations under test always release some. */
static void
Fill(unsigned char* Buffer, ULONG Length, unsigned Seed)
{
    unsigned long long State = Seed * 2654435761u + 12345;
    for (ULONG i = 0; i < Length; ++i)
    {
        State ^= State << 13;
        State ^= State >> 7;
        State ^= State << 17;
        Buffer[i] = (unsigned char)(State >> 32);
    }
}

static void
Expected(unsigned char* Buffer, ULONGLONG Offset, ULONG Length, unsigned Seed)
{
    std::vector<unsigned char> Full(Offset + Length);

    Fill(Full.data(), (ULONG)Full.size(), Seed);
    std::memcpy(Buffer, Full.data() + Offset, Length);
}

static void
VerifyContent(PNtfsFileRecord File, ULONGLONG Offset, ULONG Length, unsigned Seed)
{
    std::vector<unsigned char> Want(Length);
    std::vector<unsigned char> Actual(Length);
    ULONG Read = Length;

    Expected(Want.data(), Offset, Length, Seed);
    Check(NT_SUCCESS(NtfsFileRecordCopyData(File, TypeData, nullptr, Actual.data(), &Read, Offset)) &&
          Read == 0,
          "read back victim content");
    Check(!std::memcmp(Want.data(), Actual.data(), Length),
          "victim content survived the operation");
}

static void
WriteAll(PNtfsFileRecord File, PWSTR StreamName, PUCHAR Buffer, ULONG Length, LONGLONG Offset)
{
    LARGE_INTEGER Position;
    ULONG Written = Length;

    Position.QuadPart = Offset;
    Check(NT_SUCCESS(NtfsFileRecordWriteFileData(File, TypeData, StreamName, Buffer, &Written, &Position)) &&
          Written == Length,
          "write fixture data");
}

static PNtfsFileRecord
CreateVictim()
{
    WCHAR RootPath[] = L"\\";
    WCHAR Leaf[] = L"victim";
    PNtfsFileRecord Root;
    PNtfsFileRecord File = nullptr;

    Check(NT_SUCCESS(NtfsMasterFileTableGetFileRecordFromQuery(NtfsVolumeGetMft(Volume), RootPath, &Root)),
          "open root");
    Check(NT_SUCCESS(NtfsMasterFileTableCreateFileWithEas(NtfsVolumeGetMft(Volume), Root, Leaf, 6,
                                                          FALSE, 0, TRUE, nullptr, 0, &File)),
          "create victim");
    NtfsFileRecordDestroy(Root);
    return File;
}

static void
SetupVictimData(ULONG Length, unsigned Seed)
{
    WCHAR Path[] = L"\\victim";
    PNtfsFileRecord File = CreateVictim();
    std::vector<unsigned char> Data(Length);

    Fill(Data.data(), Length, Seed);
    WriteAll(File, nullptr, Data.data(), Length, 0);
    NtfsFileRecordDestroy(File);
    File = Lookup(Path);
    VerifyContent(File, 0, Length < 4096 ? Length : 4096, Seed);
    NtfsFileRecordDestroy(File);
}

static void
SetupCompressionFixture()
{
    WCHAR Path[] = L"\\victim";
    PNtfsFileRecord File;

    SetupVictimData(VICTIM_SIZE, 7);
    File = Lookup(Path);
    Check(NT_SUCCESS(NtfsFileRecordSetCompression(File, nullptr, TRUE)), "compress the fixture");
    NtfsFileRecordDestroy(File);
}

static void
MapBitmapExtents()
{
    PNtfsFileRecord BitmapFile = nullptr;
    ULONG Length = sizeof(Shadow);
    ULONGLONG Start = 0, Size = 0;

    /*
     * $Bitmap is record 6. The by-reference open needs the sequence number,
     * which fresh formatters leave low; probe the small range.
     */
    for (ULONG Sequence = 1; Sequence <= 64 && !BitmapFile; ++Sequence)
    {
        ULONGLONG Reference = ((ULONGLONG)Sequence << 48) | 6;
        if (NT_SUCCESS(NtfsMasterFileTableGetFileRecordByReference(NtfsVolumeGetMft(Volume),
                                                                   Reference, &BitmapFile)))
        {
            break;
        }
    }
    Check(BitmapFile != nullptr, "open the $Bitmap record");

    NtfsRetrievalExtent Extents[16];
    ULONG Count = 16;
    ULONGLONG Vcn = 0;
    Check(NT_SUCCESS(NtfsFileRecordQueryRetrievalPointers(BitmapFile, TypeData, nullptr, 0,
                                                          &Vcn, Extents, &Count)),
          "map the bitmap extents");
    Check(Vcn == 0 && Count >= 1 && Count < 16, "bitmap extent query shape");

    NtfsVolumeInformation Info;
    Check(NT_SUCCESS(NtfsVolumeQueryInformation(Volume, &Info)), "query volume geometry");
    ClusterBytes = Info.BytesPerCluster;

    ULONGLONG Base = 0;
    ULONGLONG AtVcn = 0;
    unsigned Used = 0;
    for (ULONG i = 0; i < Count; ++i)
    {
        if (Extents[i].Lcn < 0)
        {
            AtVcn = Extents[i].NextVcn;
            continue;
        }
        ULONGLONG Clusters = Extents[i].NextVcn - AtVcn;
        ExtentStart[Used] = (ULONGLONG)Extents[i].Lcn * ClusterBytes;
        ExtentEnd[Used] = ExtentStart[Used] + Clusters * ClusterBytes;
        ExtentBase[Used] = Base;
        Base += Clusters * ClusterBytes / 8;
        ++Used;
        AtVcn = Extents[i].NextVcn;
    }
    ExtentCount = Used;
    Check(ExtentCount != 0, "bitmap has physical extents");

    std::memset(Shadow, 0, sizeof(Shadow));
    Check(NT_SUCCESS(NtfsVolumeReadBitmap(Volume, 0, &Start, &Size, Shadow, &Length)) &&
          Start == 0 && Length <= sizeof(Shadow),
          "snapshot the allocation bitmap");
    ShadowBytes = Length;
    Check(Size / 8 <= ShadowBytes, "shadow covers the volume bitmap");
    NtfsFileRecordDestroy(BitmapFile);
}

static LONGLONG
FreeClusters()
{
    LARGE_INTEGER Count;

    Check(NT_SUCCESS(NtfsVolumeGetFreeClusters(Volume, &Count)), "read free cluster count");
    return Count.QuadPart;
}

static LONGLONG
RemountFreeClusters(const char* Image)
{
    LARGE_INTEGER Count;

    Unmount();
    Mount(Image);
    Check(NT_SUCCESS(NtfsVolumeGetFreeClusters(Volume, &Count)), "read free cluster count after remount");
    return Count.QuadPart;
}

static void
ArmFaultInjection()
{
    ReleaseWritesSeen = 0;
    FailedReleaseWrites = 0;
    AllocWritesSeen = 0;
    OtherBitmapWrites = 0;
    Armed = true;
}

static void
ReportAndCheckInjection(const char* Operation, NTSTATUS Status)
{
    Armed = false;
    std::printf("operation %s status 0x%lx release-writes %u alloc-writes %u other-bitmap-writes %u failed-release-writes %u\n",
                Operation, (unsigned long)Status, ReleaseWritesSeen, AllocWritesSeen,
                OtherBitmapWrites, FailedReleaseWrites);
    Check(ReleaseWritesSeen != 0, "the operation attempts a cluster release");
    if (Inject)
    {
        Check(FailedReleaseWrites == 1, "exactly one release write failed");
        Check(Status == STATUS_SUCCESS,
              "a failed post-commit cluster release must not fail the committed operation");
    }
    else
    {
        Check(FailedReleaseWrites == 0, "control run fault count");
        Check(Status == STATUS_SUCCESS, "control operation succeeds");
    }
}

static void
CheckLeakAccounting(const char* Image, LONGLONG FreeBefore)
{
    LONGLONG FreeAfter = RemountFreeClusters(Image);

    std::printf("free-before %lld free-after %lld\n", (long long)FreeBefore, (long long)FreeAfter);
    if (Inject)
        Check(FreeAfter <= FreeBefore, "the rolled-back release frees nothing");
    else
        Check(FreeAfter > FreeBefore, "control run frees the released clusters");
}

static void
RunTruncate(const char* Image, bool Sparse)
{
    WCHAR Path[] = L"\\victim";
    PNtfsFileRecord File;

    SetupVictimData(VICTIM_SIZE, 11);
    if (Sparse)
    {
        File = Lookup(Path);
        Check(NT_SUCCESS(NtfsFileRecordSetSparse(File, TypeData, nullptr, TRUE)), "mark victim sparse");
        NtfsFileRecordDestroy(File);
    }

    MapBitmapExtents();
    const LONGLONG FreeBefore = FreeClusters();
    File = Lookup(Path);
    ArmFaultInjection();
    NTSTATUS Status = NtfsFileRecordSetFileDataSize(File, TypeData, nullptr, VICTIM_KEPT);
    ReportAndCheckInjection(Sparse ? "sparse-truncate" : "truncate", Status);
    NtfsFileRecordDestroy(File);

    File = Lookup(Path);
    NtfsDataStreamInformation Streams[4];
    ULONG StreamCount = 4;
    Check(NT_SUCCESS(NtfsFileRecordQueryDataStreams(File, Streams, &StreamCount)) &&
          StreamCount == 1 && Streams[0].DataSize == VICTIM_KEPT,
          "truncated size committed");
    VerifyContent(File, 0, VICTIM_KEPT, 11);
    NtfsFileRecordDestroy(File);
    CheckLeakAccounting(Image, FreeBefore);
}

static void
RunZeroData(const char* Image)
{
    WCHAR Path[] = L"\\victim";
    PNtfsFileRecord File;

    SetupVictimData(VICTIM_SIZE, 13);
    File = Lookup(Path);
    Check(NT_SUCCESS(NtfsFileRecordSetSparse(File, TypeData, nullptr, TRUE)), "mark victim sparse");
    NtfsFileRecordDestroy(File);

    MapBitmapExtents();
    const LONGLONG FreeBefore = FreeClusters();
    File = Lookup(Path);
    ArmFaultInjection();
    NTSTATUS Status = NtfsFileRecordSetZeroData(File, TypeData, nullptr, VICTIM_KEPT, VICTIM_SIZE - VICTIM_KEPT);
    ReportAndCheckInjection("zero-data", Status);
    NtfsFileRecordDestroy(File);

    File = Lookup(Path);
    std::vector<unsigned char> Zeros(4096, 0);
    std::vector<unsigned char> Actual(4096);
    ULONG Read = (ULONG)Actual.size();
    Check(NT_SUCCESS(NtfsFileRecordCopyData(File, TypeData, nullptr, Actual.data(), &Read, VICTIM_KEPT)) &&
          Read == 0 && !std::memcmp(Actual.data(), Zeros.data(), sizeof(Zeros)),
          "zeroed range reads as zero");
    VerifyContent(File, 0, 4096, 13);
    NtfsFileRecordDestroy(File);
    CheckLeakAccounting(Image, FreeBefore);
}

static void
RunCompressionChange(const char* Image, bool Compress)
{
    WCHAR Path[] = L"\\victim";
    PNtfsFileRecord File;

    if (Compress)
        SetupVictimData(VICTIM_SIZE, 7);
    else
        SetupCompressionFixture();

    MapBitmapExtents();
    const LONGLONG FreeBefore = FreeClusters();
    File = Lookup(Path);
    ArmFaultInjection();
    NTSTATUS Status = NtfsFileRecordSetCompression(File, nullptr, Compress ? TRUE : FALSE);
    ReportAndCheckInjection(Compress ? "compress" : "decompress", Status);
    NtfsFileRecordDestroy(File);

    File = Lookup(Path);
    BOOLEAN Compressed;
    Check(NT_SUCCESS(NtfsFileRecordGetCompression(File, nullptr, &Compressed)) &&
          Compressed == Compress,
          "compression state committed");
    VerifyContent(File, 0, 4096, 7);
    VerifyContent(File, VICTIM_SIZE - 4096, 4096, 7);
    NtfsFileRecordDestroy(File);
    RemountFreeClusters(Image);
}

static void
RunCompressedRewrite(const char* Image)
{
    WCHAR Path[] = L"\\victim";
    PNtfsFileRecord File;
    std::vector<unsigned char> Replacement(64 * 1024);

    SetupCompressionFixture();
    Fill(Replacement.data(), (ULONG)Replacement.size(), 29);

    MapBitmapExtents();
    const LONGLONG FreeBefore = FreeClusters();
    File = Lookup(Path);
    ArmFaultInjection();
    LARGE_INTEGER Offset;
    Offset.QuadPart = 0;
    ULONG Length = (ULONG)Replacement.size();
    NTSTATUS Status = NtfsFileRecordWriteFileData(File, TypeData, nullptr,
                                                  Replacement.data(), &Length, &Offset);
    ReportAndCheckInjection("compressed-rewrite", Status);
    NtfsFileRecordDestroy(File);

    File = Lookup(Path);
    std::vector<unsigned char> Actual(Replacement.size());
    ULONG Read = (ULONG)Actual.size();
    Check(NT_SUCCESS(NtfsFileRecordCopyData(File, TypeData, nullptr, Actual.data(), &Read, 0)) && Read == 0,
          "read rewritten data");
    Check(!std::memcmp(Actual.data(), Replacement.data(), Replacement.size()),
          "rewritten compressed content committed");
    VerifyContent(File, VICTIM_SIZE - 4096, 4096, 7);
    NtfsFileRecordDestroy(File);
    RemountFreeClusters(Image);
}

static void
RunCompressedShrink(const char* Image)
{
    WCHAR Path[] = L"\\victim";
    PNtfsFileRecord File;

    SetupCompressionFixture();

    MapBitmapExtents();
    const LONGLONG FreeBefore = FreeClusters();
    File = Lookup(Path);
    ArmFaultInjection();
    NTSTATUS Status = NtfsFileRecordSetFileDataSize(File, TypeData, nullptr, VICTIM_KEPT);
    ReportAndCheckInjection("compressed-shrink", Status);
    NtfsFileRecordDestroy(File);

    File = Lookup(Path);
    BOOLEAN Compressed;
    NtfsDataStreamInformation Streams[4];
    ULONG StreamCount = 4;
    Check(NT_SUCCESS(NtfsFileRecordQueryDataStreams(File, Streams, &StreamCount)) &&
          StreamCount == 1 && Streams[0].DataSize == VICTIM_KEPT,
          "shrunk compressed size committed");
    Check(NT_SUCCESS(NtfsFileRecordGetCompression(File, nullptr, &Compressed)) && Compressed,
          "file stays compressed");
    VerifyContent(File, 0, VICTIM_KEPT, 7);
    NtfsFileRecordDestroy(File);
    CheckLeakAccounting(Image, FreeBefore);
}

static void
RunDeleteNamedStream(const char* Image)
{
    WCHAR Path[] = L"\\victim";
    WCHAR StreamName[] = L"payload";
    PNtfsFileRecord File;
    std::vector<unsigned char> Data(STREAM_SIZE);

    File = CreateVictim();
    Fill(Data.data(), (ULONG)Data.size(), 17);
    WriteAll(File, StreamName, Data.data(), (ULONG)Data.size(), 0);
    NtfsFileRecordDestroy(File);

    MapBitmapExtents();
    const LONGLONG FreeBefore = FreeClusters();
    File = Lookup(Path);
    ArmFaultInjection();
    NTSTATUS Status = NtfsFileRecordDeleteNamedDataStream(File, StreamName);
    ReportAndCheckInjection("delete-named-stream", Status);
    NtfsFileRecordDestroy(File);

    File = Lookup(Path);
    NtfsDataStreamInformation Streams[8];
    ULONG StreamCount = 8;
    Check(NT_SUCCESS(NtfsFileRecordQueryDataStreams(File, Streams, &StreamCount)),
          "query surviving streams");
    for (ULONG i = 0; i < StreamCount; ++i)
        Check(!(Streams[i].NameLength == 7 &&
                !std::memcmp(Streams[i].Name, StreamName, 7 * sizeof(WCHAR))),
              "named stream deletion committed");
    NtfsFileRecordDestroy(File);
    CheckLeakAccounting(Image, FreeBefore);
}

int main(int argc, char** argv)
{
    Check(argc >= 4, "expected an image, operation and mode");
    Inject = !std::strcmp(argv[3], "inject");
    Check(Inject || !std::strcmp(argv[3], "control"), "expected a control or inject mode");

    Mount(argv[1]);
    if (!std::strcmp(argv[2], "truncate"))
        RunTruncate(argv[1], false);
    else if (!std::strcmp(argv[2], "sparse-truncate"))
        RunTruncate(argv[1], true);
    else if (!std::strcmp(argv[2], "zero-data"))
        RunZeroData(argv[1]);
    else if (!std::strcmp(argv[2], "compress"))
        RunCompressionChange(argv[1], true);
    else if (!std::strcmp(argv[2], "decompress"))
        RunCompressionChange(argv[1], false);
    else if (!std::strcmp(argv[2], "compressed-rewrite"))
        RunCompressedRewrite(argv[1]);
    else if (!std::strcmp(argv[2], "compressed-shrink"))
        RunCompressedShrink(argv[1]);
    else if (!std::strcmp(argv[2], "delete-named-stream"))
        RunDeleteNamedStream(argv[1]);
    else
        Check(false, "unknown operation");
    Unmount();
    std::printf("release-status %s %s complete\n", argv[2], argv[3]);
    return 0;
}
