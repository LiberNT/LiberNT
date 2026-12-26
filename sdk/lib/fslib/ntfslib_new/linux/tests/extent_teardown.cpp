/*
 * PROJECT:     LiberNT NTFS tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Delete a file whose attributes spill more than 64 extension records
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>
#include <unistd.h>
#include <ntfs_linux.h>

static PNtfsVolume Volume;
static size_t FailAllocationSize;
static unsigned ArrayAllocationFailures;

extern "C" void* __real_NtfsAllocatePoolWithTag(POOL_TYPE PoolType, size_t Size, ULONG Tag);
extern "C" void*
__wrap_NtfsAllocatePoolWithTag(POOL_TYPE PoolType, size_t Size, ULONG Tag)
{
    if (FailAllocationSize && Size == FailAllocationSize &&
        Tag == (ULONG)'$MFT')
    {
        ++ArrayAllocationFailures;
        FailAllocationSize = 0;
        return nullptr;
    }
    return __real_NtfsAllocatePoolWithTag(PoolType, Size, Tag);
}

static void
Check(bool Condition, const char* Message)
{
    if (!Condition)
    {
        std::fprintf(stderr, "extent_teardown: %s\n", Message);
        std::exit(1);
    }
}

static std::vector<WCHAR>
Wide(const std::string& Text)
{
    return std::vector<WCHAR>(Text.begin(), Text.end());
}

static std::vector<WCHAR>
WideTerminated(const std::string& Text)
{
    std::vector<WCHAR> Result = Wide(Text);

    Result.push_back(0);
    return Result;
}

static PNtfsFileRecord
TryLookup(const std::string& Path)
{
    std::vector<WCHAR> Query = WideTerminated(Path);
    PNtfsFileRecord Record = nullptr;

    if (!NT_SUCCESS(NtfsMasterFileTableGetFileRecordFromQuery(NtfsVolumeGetMft(Volume), Query.data(), &Record)))
        return nullptr;
    return Record;
}

static PNtfsFileRecord
Lookup(const std::string& Path)
{
    PNtfsFileRecord Record = TryLookup(Path);

    Check(Record != nullptr, "lookup");
    return Record;
}

static unsigned
Read16(const unsigned char* At)
{
    return At[0] | ((unsigned)At[1] << 8);
}

static ULONGLONG
Read64(const unsigned char* At)
{
    ULONGLONG Value = 0;

    for (unsigned Index = 0; Index < 8; ++Index)
        Value |= (ULONGLONG)At[Index] << (8 * Index);
    return Value;
}

static unsigned
CountExtentsOffline(int ImageFd, ULONGLONG TargetRecord, ULONGLONG ImageLength)
{
    unsigned char Boot[512];
    unsigned char Buffer[4096];
    unsigned Count = 0;

    Check(pread(ImageFd, Boot, sizeof(Boot), 0) == (ssize_t)sizeof(Boot), "read boot sector");
    const unsigned Sector = Read16(Boot + 0x0B);
    const signed char RawRecordSize = (signed char)Boot[0x40];
    const unsigned RecordSize = RawRecordSize < 0
        ? (1u << -RawRecordSize)
        : (unsigned)RawRecordSize * Sector * Boot[0x0D];
    Check((Sector == 512 || Sector == 4096) && RecordSize >= 1024 && RecordSize <= sizeof(Buffer),
          "supported geometry");

    for (ULONGLONG Offset = 0; Offset + RecordSize <= ImageLength; Offset += RecordSize)
    {
        if (pread(ImageFd, Buffer, RecordSize, (off_t)Offset) != (ssize_t)RecordSize)
            break;
        if (std::memcmp(Buffer, "FILE", 4) != 0)
            continue;

        const unsigned UsaOffset = Read16(Buffer + 4);
        const unsigned UsaCount = Read16(Buffer + 6);
        if (UsaCount == 0 || UsaCount > RecordSize / Sector + 1 ||
            UsaOffset + 2 * UsaCount > RecordSize)
        {
            continue;
        }

        bool FixupMatches = true;
        for (unsigned Index = 1; Index < UsaCount; ++Index)
        {
            if (Read16(Buffer + Index * Sector - 2) != Read16(Buffer + UsaOffset))
            {
                FixupMatches = false;
                break;
            }
        }
        if (!FixupMatches)
            continue;

        const unsigned Flags = Read16(Buffer + 0x16);
        if (!(Flags & 1))
            continue;
        if ((Read64(Buffer + 0x20) & 0x0000FFFFFFFFFFFFULL) == (TargetRecord & 0x0000FFFFFFFFFFFFULL) &&
            Read64(Buffer + 0x20) != 0)
        {
            ++Count;
        }
    }
    return Count;
}

static PNtfsFileRecord
CreateTarget(const std::string& Name)
{
    PNtfsFileRecord Parent = Lookup("\\");
    std::vector<WCHAR> Leaf = Wide(Name);
    PNtfsFileRecord File = nullptr;

    Check(NT_SUCCESS(NtfsMasterFileTableCreateFileWithEas(NtfsVolumeGetMft(Volume), Parent, Leaf.data(),
                                                          (ULONG)Leaf.size(), FALSE, 0, TRUE, nullptr, 0,
                                                          &File)),
          "create target");
    NtfsFileRecordDestroy(Parent);
    return File;
}

static void
CreateStream(PNtfsFileRecord File, unsigned Index)
{
    char Name[128];
    std::vector<WCHAR> StreamName;

    std::snprintf(Name, sizeof(Name),
                  "stream-%04u-with-a-long-enough-tail-to-spill-the-record", Index);
    StreamName = WideTerminated(Name);
    Check(NT_SUCCESS(NtfsFileRecordCreateNamedDataStream(File, StreamName.data())),
          "create named stream");
}

static void
CreateInitialSpillStream(PNtfsFileRecord File)
{
    WCHAR StreamName[] = L"spill";
    UCHAR Payload[512] = {};
    ULONG Length = sizeof(Payload);
    LARGE_INTEGER Offset = {};

    Check(NT_SUCCESS(NtfsFileRecordCreateNamedDataStream(File, StreamName)),
          "create initial spill stream");
    Check(NT_SUCCESS(NtfsFileRecordWriteFileData(File, TypeData, StreamName, Payload, &Length, &Offset)) &&
          Length == sizeof(Payload),
          "write initial spill stream");
}

static NTSTATUS
DeleteStatus(const std::string& Path)
{
    std::vector<WCHAR> Query = Wide(Path);

    return NtfsMasterFileTableDeleteFile(NtfsVolumeGetMft(Volume), Query.data(), (ULONG)Query.size(), FALSE);
}

static void
Delete(const std::string& Path)
{
    NTSTATUS Status = DeleteStatus(Path);

    if (!NT_SUCCESS(Status))
    {
        std::fprintf(stderr, "extent_teardown: delete the only name failed: 0x%lx\n", (unsigned long)Status);
        std::exit(1);
    }
}

int
main(int argc, char** argv)
{
    static const char Target[] = "\\target-with-a-reasonably-long-first-name.bin";
    unsigned StreamCount = 0;
    unsigned Extents = 0;
    ULONGLONG TargetReference;
    ULONGLONG ImageLength;
    PNtfsFileRecord File;
    int ImageFd;
    ULONG Sector;

    Check(argc == 2, "expected a disposable NTFS image");
    Check(NT_SUCCESS(NtfsDiskInitializeLinuxWritable(argv[1], &Sector)), "open backing device");
    ImageFd = NtfsDiskFdLinux();
    ImageLength = (ULONGLONG)lseek(ImageFd, 0, SEEK_END);
    Check(ImageLength >= 16 * 1024 * 1024, "image size");
    NtfsSetReadOnlyMode(FALSE);
    Check(NT_SUCCESS(NtfsProbePartitionAndOpenVolume(Sector, &Volume)), "mount volume");

    File = CreateTarget(Target + 1);
    TargetReference = NtfsFileRecordGetReference(File);
    CreateInitialSpillStream(File);

    for (unsigned Index = 0; Index < 900 && Extents <= 64; ++Index)
    {
        CreateStream(File, Index);
        ++StreamCount;
        if ((Index % 16) == 15)
            Extents = CountExtentsOffline(ImageFd, TargetReference, ImageLength);
    }
    Extents = CountExtentsOffline(ImageFd, TargetReference, ImageLength);
    Check(Extents > 64, "construction did not reach enough extension records");
    std::printf("target spans %u extension records over %u named streams\n", Extents, StreamCount);
    NtfsFileRecordDestroy(File);

    /* Fail the reference array, then the scratch space for record pointers. */
    for (size_t Size : {8 * sizeof(ULONGLONG), Extents * sizeof(PNtfsFileRecord)})
    {
        FailAllocationSize = Size;
        ArrayAllocationFailures = 0;
        NTSTATUS InjectedStatus = DeleteStatus(Target);
        if (InjectedStatus != STATUS_INSUFFICIENT_RESOURCES)
        {
            std::fprintf(stderr, "extent_teardown: injected-delete status 0x%lx, extents %u\n",
                         (unsigned long)InjectedStatus, Extents);
            std::exit(1);
        }
        Check(ArrayAllocationFailures == 1, "extent-array allocation injection did not fire");
        File = TryLookup(Target);
        Check(File != nullptr, "allocation failure removed the file name");
        NtfsFileRecordDestroy(File);
        Check(CountExtentsOffline(ImageFd, TargetReference, ImageLength) == Extents,
              "allocation failure partially tore down extension records");
    }

    Delete(Target);
    Check(TryLookup(Target) == nullptr, "the file is gone after the delete");
    Check(CountExtentsOffline(ImageFd, TargetReference, ImageLength) == 0,
          "extension records survived the teardown");

    NtfsVolumeDestroy(Volume);
    NtfsDiskCloseLinux();
    std::printf("Deleted a file spanning more than 64 extension records.\n");
    return 0;
}
