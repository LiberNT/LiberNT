/*
 * PROJECT:     LiberNT NTFS tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Streams keep their own clusters while other attributes of the file change size
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>
#include <ntfs_linux.h>

static const ULONG LargeSize = 65536;

static PNtfsVolume Volume;
static unsigned Checks, Failures;

static void
Need(bool Condition, const char* Message)
{
    if (!Condition)
    {
        std::fprintf(stderr, "stream_resize: %s\n", Message);
        std::exit(2);
    }
}

static void
Check(bool Condition, char File, ULONG Step, const char* Message)
{
    Checks++;
    if (Condition)
        return;
    Failures++;
    std::fprintf(stderr, "stream_resize: file %c step %u: %s\n", File, (unsigned)Step, Message);
}

static PNtfsFileRecord
Open(char Name)
{
    WCHAR Path[] = {'\\', (WCHAR)Name, 0};
    PNtfsFileRecord File = nullptr;

    Need(NT_SUCCESS(NtfsMasterFileTableGetFileRecordFromQuery(NtfsVolumeGetMft(Volume), Path, &File)), "open a file");
    return File;
}

static PNtfsFileRecord
Create(char Name)
{
    WCHAR RootPath[] = {'\\', 0}, Leaf[] = {(WCHAR)Name};
    PNtfsFileRecord Root = nullptr, File = nullptr;

    Need(NT_SUCCESS(NtfsMasterFileTableGetFileRecordFromQuery(NtfsVolumeGetMft(Volume), RootPath, &Root)), "root");
    Need(NT_SUCCESS(NtfsMasterFileTableCreateFileWithEas(NtfsVolumeGetMft(Volume), Root, Leaf, 1, FALSE, 0, TRUE,
                                                         nullptr, 0, &File)),
         "create a file");
    NtfsFileRecordDestroy(Root);
    return File;
}

static NTSTATUS
Write(PNtfsFileRecord File, PWSTR Stream, UCHAR Value, ULONG Length)
{
    std::vector<UCHAR> Data(Length, Value);
    LARGE_INTEGER Offset = {};
    ULONG Written = Length;
    NTSTATUS Status = NtfsFileRecordWriteFileData(File, TypeData, Stream, Data.data(), &Written, &Offset);

    return NT_SUCCESS(Status) && Written != Length ? STATUS_END_OF_FILE : Status;
}

static void
AddLargeStream(PNtfsFileRecord File, PWSTR Stream, UCHAR Value)
{
    Need(NT_SUCCESS(NtfsFileRecordCreateNamedDataStream(File, Stream)), "create a stream");
    Need(NT_SUCCESS(Write(File, Stream, Value, LargeSize)), "write a stream");
}

static bool
Holds(PNtfsFileRecord File, PWSTR Stream, UCHAR Value, ULONG Length)
{
    std::vector<UCHAR> Data(Length + 1, (UCHAR)~Value);
    ULONG Left = Length + 1;

    if (!NT_SUCCESS(NtfsFileRecordCopyData(File, TypeData, Stream, Data.data(), &Left, 0)) || Left != 1)
        return false;
    for (ULONG Index = 0; Index < Length; Index++)
    {
        if (Data[Index] != Value)
            return false;
    }
    return true;
}

static ULONGLONG
FirstCluster(PNtfsFileRecord File, PWSTR Stream)
{
    NtfsRetrievalExtent Extent = {};
    ULONGLONG Start = 0;
    ULONG Count = 1;
    NTSTATUS Status = NtfsFileRecordQueryRetrievalPointers(File, TypeData, Stream, 0, &Start, &Extent, &Count);

    return (NT_SUCCESS(Status) || Status == STATUS_BUFFER_OVERFLOW) && Count == 1 ? (ULONGLONG)Extent.Lcn : 0;
}

static void
CheckBoth(PNtfsFileRecord File, char Name, ULONG Step, const ULONGLONG Clusters[2])
{
    WCHAR First[] = {'a', 0}, Second[] = {'b', 0};

    Check(Holds(File, First, 0xA1, LargeSize), Name, Step, "the first stream has other data");
    Check(Holds(File, Second, 0xB2, LargeSize), Name, Step, "the second stream has other data");
    Check(FirstCluster(File, First) == Clusters[0], Name, Step, "the first stream maps other clusters");
    Check(FirstCluster(File, Second) == Clusters[1], Name, Step, "the second stream maps other clusters");
}

static void
Finish(PNtfsFileRecord File, char Name)
{
    WCHAR First[] = {'a', 0}, Second[] = {'b', 0};

    Check(NT_SUCCESS(NtfsFileRecordSetFileDataSize(File, TypeData, First, 4096)), Name, 0, "the first stream was not cut");
    Check(Holds(File, First, 0xA1, 4096), Name, 0, "the cut stream has other data");
    Check(Holds(File, Second, 0xB2, LargeSize), Name, 0, "cutting one stream changed the other");
    NtfsFileRecordDestroy(File);
    File = Open(Name);
    Check(Holds(File, First, 0xA1, 4096), Name, 0, "the cut stream has other data after opening the file again");
    Check(Holds(File, Second, 0xB2, LargeSize), Name, 0, "the other stream has other data after opening the file again");
    NtfsFileRecordDestroy(File);
}

/* The unnamed stream stays in the record, before the two others, while its size changes. */
static void
ResizeUnnamed(char Name, ULONG Growth, bool SetSize)
{
    WCHAR First[] = {'a', 0}, Second[] = {'b', 0};
    PNtfsFileRecord File = Create(Name);
    ULONGLONG Clusters[2];
    ULONG Size;

    Need(NT_SUCCESS(Write(File, nullptr, 0xC3, 1)), "write the unnamed stream");
    AddLargeStream(File, First, 0xA1);
    AddLargeStream(File, Second, 0xB2);
    Clusters[0] = FirstCluster(File, First);
    Clusters[1] = FirstCluster(File, Second);
    Need(Clusters[0] && Clusters[1] && Clusters[0] != Clusters[1], "find the clusters of the streams");
    CheckBoth(File, Name, 0, Clusters);
    for (Size = Growth; Size <= 240; Size += Growth)
    {
        Check(NT_SUCCESS(SetSize ? NtfsFileRecordSetFileDataSize(File, TypeData, nullptr, Size)
                                 : Write(File, nullptr, 0xC3, Size)),
              Name, Size, "the unnamed stream did not grow");
        CheckBoth(File, Name, Size, Clusters);
    }
    while (SetSize && Size > Growth)
    {
        Size -= Growth;
        Check(NT_SUCCESS(NtfsFileRecordSetFileDataSize(File, TypeData, nullptr, Size - Growth)), Name, Size,
              "the unnamed stream did not shrink");
        CheckBoth(File, Name, Size, Clusters);
    }
    Finish(File, Name);
}

/* New streams go to other records once the file has an attribute list, which grows in the base record. */
static void
GrowAttributeList(char Name, ULONG NameLength)
{
    WCHAR First[] = {'a', 0}, Second[] = {'b', 0}, Added[64];
    PNtfsFileRecord File = Create(Name);
    ULONGLONG Clusters[2];

    Need(NT_SUCCESS(Write(File, nullptr, 0xC3, 1)), "write the unnamed stream");
    AddLargeStream(File, First, 0xA1);
    AddLargeStream(File, Second, 0xB2);
    Clusters[0] = FirstCluster(File, First);
    Clusters[1] = FirstCluster(File, Second);
    for (ULONG Step = 1; Step <= 40; Step++)
    {
        for (ULONG Index = 0; Index < NameLength; Index++)
            Added[Index] = 'x';
        Added[0] = (WCHAR)('A' + Step / 10);
        Added[1] = (WCHAR)('0' + Step % 10);
        Added[NameLength] = 0;
        Check(NT_SUCCESS(NtfsFileRecordCreateNamedDataStream(File, Added)), Name, Step, "a stream was not created");
        Check(NT_SUCCESS(Write(File, Added, 0xD4, 200)), Name, Step, "a stream was not written");
        CheckBoth(File, Name, Step, Clusters);
    }
    Finish(File, Name);
}

int
main(int argc, char** argv)
{
    ULONG Sector;

    Need(argc == 2, "usage: stream_resize <image>");
    Need(NT_SUCCESS(NtfsDiskInitializeLinuxWritable(argv[1], &Sector)), "open the image for writing");
    NtfsSetReadOnlyMode(FALSE);
    Need(NT_SUCCESS(NtfsProbePartitionAndOpenVolume(512, &Volume)), "mount the volume");

    ResizeUnnamed('a', 8, false);
    ResizeUnnamed('b', 8, true);
    ResizeUnnamed('c', 80, false);
    ResizeUnnamed('d', 80, true);
    ResizeUnnamed('e', 24, true);
    GrowAttributeList('f', 2);
    GrowAttributeList('g', 7);
    GrowAttributeList('h', 23);
    NtfsVolumeDestroy(Volume);

    std::printf("stream_resize: %u checks, %u failures\n", Checks, Failures);
    return Failures ? 1 : 0;
}
