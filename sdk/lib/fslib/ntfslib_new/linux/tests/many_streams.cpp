/*
 * PROJECT:     LiberNT NTFS tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A file takes any number of named streams of any size, and loses them again
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <algorithm>
#include <vector>
#include <cerrno>
#include <sys/syscall.h>
#include <unistd.h>
#include <ntfs_linux.h>

static unsigned Streams = 100;

struct Shape
{
    char Name;
    ULONG MainSize;
    ULONG FirstSize;
    ULONG Size;
    bool Growing;
};

static const Shape Shapes[] =
{
    { 'a', 1, 0, 0, false },
    { 'b', 1, 0, 1, false },
    { 'c', 1, 0, 20, false },
    { 'd', 1, 0, 118, false },
    { 'e', 1, 0, 400, false },
    { 'f', 1, 65536, 20, false },
    { 'g', 1, 65536, 120, false },
    { 'h', 65536, 4096, 118, false },
    { 'i', 300, 0, 8, true },
    { 'j', 1, 0, 0, true },
};

static PNtfsVolume Volume;
static unsigned Checks, Failures;
static unsigned WritesLeft;

/* The write that names the new list in the base record of the file, and what was refused after it */
enum Refusal { NothingRefused, RefusedBefore, RefusedRecord, RefusedBitmap };
static off64_t BaseRecord;
static bool Switched;
static Refusal Last;

/* Takes the place of the C library's: the write WritesLeft counts down to is refused. */
extern "C" ssize_t
pwrite64(int File, const void* Buffer, size_t Length, off64_t Offset)
{
    const bool Armed = WritesLeft != 0;
    ssize_t Written;

    if (WritesLeft && --WritesLeft == 0)
    {
        Last = !Switched ? RefusedBefore : Length == 1 ? RefusedBitmap : RefusedRecord;
        errno = EIO;
        return -1;
    }
    Written = syscall(SYS_pwrite64, File, Buffer, Length, Offset);
    if (Armed && Offset == BaseRecord && Written == (ssize_t)Length)
        Switched = true;
    return Written;
}

static void
Need(bool Condition, const char* Message)
{
    if (!Condition)
    {
        std::fprintf(stderr, "many_streams: %s\n", Message);
        std::exit(2);
    }
}

static bool
Check(NTSTATUS Status, const Shape& Shape, unsigned Stream, const char* Message)
{
    Checks++;
    if (NT_SUCCESS(Status))
        return true;
    Failures++;
    std::fprintf(stderr, "many_streams: file %c stream %u: %s: 0x%08x\n", Shape.Name, Stream, Message, (unsigned)Status);
    return false;
}

static void
Mount(void)
{
    NtfsSetReadOnlyMode(FALSE);
    Need(NT_SUCCESS(NtfsProbePartitionAndOpenVolume(512, &Volume)), "mount the volume");
}

/* Stream 0 is the unnamed one, stream 1 the first one made. */
static ULONG
StreamSize(const Shape& Shape, unsigned Stream)
{
    if (Stream == 0)
        return Shape.MainSize;
    if (Stream == 1 && Shape.FirstSize)
        return Shape.FirstSize;
    return Shape.Growing ? 700 : Shape.Size;
}

static PWSTR
StreamName(unsigned Stream, WCHAR Name[4])
{
    if (Stream == 0)
        return nullptr;
    Name[0] = (WCHAR)('a' + Stream % 10);
    Name[1] = (WCHAR)('0' + Stream / 100);
    Name[2] = (WCHAR)('0' + Stream / 10 % 10);
    Name[3] = 0;
    return Name;
}

static std::vector<UCHAR>
StreamData(const Shape& Shape, unsigned Stream)
{
    std::vector<UCHAR> Data(StreamSize(Shape, Stream));

    for (size_t Index = 0; Index < Data.size(); Index++)
        Data[Index] = (UCHAR)(Stream * 31 + Index * 7 + Index / 256);
    return Data;
}

static NTSTATUS
WriteStream(PNtfsFileRecord File, unsigned Stream, std::vector<UCHAR>& Data, size_t Length)
{
    WCHAR Name[4];
    LARGE_INTEGER Offset = {};
    ULONG Written = (ULONG)Length;
    NTSTATUS Status = STATUS_SUCCESS;

    if (Length)
        Status = NtfsFileRecordWriteFileData(File, TypeData, StreamName(Stream, Name), Data.data(), &Written, &Offset);
    return NT_SUCCESS(Status) && Written != Length ? STATUS_END_OF_FILE : Status;
}

static void
MakeFile(PNtfsFileRecord Root, const Shape& Shape)
{
    WCHAR Leaf[] = {(WCHAR)Shape.Name}, Name[4];
    PNtfsFileRecord File = nullptr;

    Need(NT_SUCCESS(NtfsMasterFileTableCreateFileWithEas(NtfsVolumeGetMft(Volume), Root, Leaf, 1, FALSE, 0, TRUE,
                                                         nullptr, 0, &File)),
         "create a file");
    for (unsigned Stream = 0; Stream <= Streams; Stream++)
    {
        std::vector<UCHAR> Data = StreamData(Shape, Stream);
        size_t First = Shape.Growing && Stream ? Shape.Size : Data.size();

        if (Stream &&
            !Check(NtfsFileRecordCreateNamedDataStream(File, StreamName(Stream, Name)), Shape, Stream, "not created"))
        {
            break;
        }
        if (!Check(WriteStream(File, Stream, Data, First), Shape, Stream, "not written"))
            break;
    }
    for (unsigned Stream = Streams; Shape.Growing && Stream; Stream--)
    {
        std::vector<UCHAR> Data = StreamData(Shape, Stream);

        if (!Check(WriteStream(File, Stream, Data, Data.size()), Shape, Stream, "not grown"))
            break;
    }
    NtfsFileRecordDestroy(File);
}

static bool
Present(unsigned Stream, unsigned Step)
{
    return Step == 0 || Stream == 0 || (Step == 2 && Stream % 2);
}

/* With Step 2 every other stream was deleted, with Step 1 all of them. */
static void
ReadFile(const Shape& Shape, unsigned Step)
{
    WCHAR Path[] = {'\\', (WCHAR)Shape.Name, 0}, Name[4];
    PNtfsFileRecord File = nullptr;

    Need(NT_SUCCESS(NtfsMasterFileTableGetFileRecordFromQuery(NtfsVolumeGetMft(Volume), Path, &File)), "open a file");
    for (unsigned Stream = 0; Stream <= Streams; Stream++)
    {
        std::vector<UCHAR> Data = StreamData(Shape, Stream), Read(Data.size() + 1);
        ULONG Left = (ULONG)Read.size();
        NTSTATUS Status = NtfsFileRecordCopyData(File, TypeData, StreamName(Stream, Name), Read.data(), &Left, 0);

        if (!Present(Stream, Step))
        {
            Checks++;
            if (Status != STATUS_NOT_FOUND)
            {
                Failures++;
                std::fprintf(stderr, "many_streams: file %c stream %u: still there: 0x%08x\n", Shape.Name, Stream,
                             (unsigned)Status);
                break;
            }
            continue;
        }
        if (NT_SUCCESS(Status) &&
            (Left != 1 || (Data.size() && std::memcmp(Read.data(), Data.data(), Data.size()))))
        {
            Status = STATUS_FILE_CORRUPT_ERROR;
        }
        if (Data.empty() && Status == STATUS_END_OF_FILE)
            Status = STATUS_SUCCESS;
        if (!Check(Status, Shape, Stream, "not read back"))
            break;
    }
    NtfsFileRecordDestroy(File);
}

static void
DeleteStreams(const Shape& Shape, unsigned Step)
{
    WCHAR Path[] = {'\\', (WCHAR)Shape.Name, 0}, Name[4];
    PNtfsFileRecord File = nullptr;

    Need(NT_SUCCESS(NtfsMasterFileTableGetFileRecordFromQuery(NtfsVolumeGetMft(Volume), Path, &File)), "open a file");
    for (unsigned Stream = Step; Stream <= Streams; Stream += 2)
    {
        if (!Check(NtfsFileRecordDeleteNamedDataStream(File, StreamName(Stream, Name)), Shape, Stream, "not deleted"))
            break;
    }
    NtfsFileRecordDestroy(File);
}

static void
Remount(void)
{
    NtfsVolumeDestroy(Volume);
    Mount();
}

struct Leftovers
{
    unsigned LostClusters, UnlistedAttributes, UnusedRecords, Other;
    unsigned Total() const { return LostClusters + UnlistedAttributes + UnusedRecords + Other; }
};

static void
Count(void* Context, NtfsCheckEvent Event, UINT64, UINT64 Argument2)
{
    Leftovers* Found = static_cast<Leftovers*>(Context);

    if (Event == NtfsCheckLostClusters)
        Found->LostClusters++;
    else if (Event == NtfsCheckAttributeListBad && Argument2 == 1)
        Found->UnlistedAttributes++;
    else if (Event == NtfsCheckRecordBitmap && Argument2 == 0)
        Found->UnusedRecords++;
    else
        Found->Other++;
}

static Leftovers
CheckVolume(void)
{
    Leftovers Found = {};
    NtfsCheckResult Result;

    Need(NT_SUCCESS(NtfsVolumeCheck(Volume, FALSE, Count, &Found, &Result)), "check the volume");
    Need(Result.Errors == Found.Total(), "account for every error");
    return Found;
}

static void
FindBaseRecord(const char* Image, const char* Name, size_t NameLength)
{
    std::vector<char> Data(32 << 20);
    std::FILE* File = std::fopen(Image, "rb");

    Need(File && std::fread(Data.data(), 1, Data.size(), File) == Data.size(), "read the image");
    std::fclose(File);
    BaseRecord = 0;
    for (size_t Offset = 0; Offset + 1024 <= Data.size(); Offset += 1024)
    {
        const char* Record = &Data[Offset];
        ULONGLONG Base;

        std::memcpy(&Base, Record + 0x20, sizeof(Base));
        if (std::memcmp(Record, "FILE", 4) || !(Record[0x16] & 1) || Base)
            continue;
        for (ULONG Position = *(const USHORT*)(Record + 0x14); Position + 0x60 < 1024;)
        {
            const ULONG Type = *(const ULONG*)(Record + Position), Length = *(const ULONG*)(Record + Position + 4);

            if (Type == 0xffffffff || Length == 0)
                break;
            if (Type == TypeFileName && (size_t)(UCHAR)Record[Position + 0x18 + 0x40] == NameLength &&
                !std::memcmp(Record + Position + 0x18 + 0x42, Name, NameLength * sizeof(WCHAR)))
            {
                Need(BaseRecord == 0 || Offset < 1 << 20 || BaseRecord == (off64_t)Offset, "one base record");
                BaseRecord = Offset;
            }
            Position += Length;
        }
    }
    Need(BaseRecord != 0, "find the base record");
}

static bool
Same(PNtfsFileRecord File, unsigned Stream, const std::vector<UCHAR>& Data)
{
    WCHAR Name[4];
    std::vector<UCHAR> Read(Data.size() + 1);
    ULONG Left = (ULONG)Read.size();

    return NT_SUCCESS(NtfsFileRecordCopyData(File, TypeData, StreamName(Stream, Name), Read.data(), &Left, 0)) &&
           Left == 1 && !std::memcmp(Read.data(), Data.data(), Data.size());
}

/* A file with a leftover grows, shrinks, takes the deleted stream again and gives it up, and new files take free records. */
static void
GoOn(const Shape& Shape, unsigned Stream)
{
    static const struct Shape New = { 'n', 300, 0, 118, false };
    WCHAR RootPath[] = {'\\', 0}, Path[] = {'\\', (WCHAR)Shape.Name, 0}, NewPath[] = {'\\', 'n', 0}, Name[4];
    PNtfsFileRecord Root = nullptr, File = nullptr;
    const unsigned Other = Streams;
    std::vector<UCHAR> Long(30000), Again(700), Data = StreamData(Shape, Other);

    for (size_t Index = 0; Index < Long.size(); Index++)
        Long[Index] = (UCHAR)(Index * 11 + Index / 251);
    for (size_t Index = 0; Index < Again.size(); Index++)
        Again[Index] = (UCHAR)(Index * 5 + 1);
    std::copy(Data.begin(), Data.end(), Long.begin());

    Need(NT_SUCCESS(NtfsMasterFileTableGetFileRecordFromQuery(NtfsVolumeGetMft(Volume), Path, &File)), "open k");
    Check(WriteStream(File, Other, Long, Long.size()), Shape, Other, "not grown beside a leftover");
    if (!Same(File, Stream, StreamData(Shape, Stream)))
    {
        Check(NtfsFileRecordCreateNamedDataStream(File, StreamName(Stream, Name)), Shape, Stream, "not made again");
        Check(WriteStream(File, Stream, Again, Again.size()), Shape, Stream, "not written again");
    }
    else
    {
        Again = StreamData(Shape, Stream);
    }
    NtfsFileRecordDestroy(File);
    Need(NT_SUCCESS(NtfsMasterFileTableGetFileRecordFromQuery(NtfsVolumeGetMft(Volume), RootPath, &Root)), "root");
    Streams = 40;
    MakeFile(Root, New);
    Streams = Other;
    NtfsFileRecordDestroy(Root);
    Remount();

    Streams = 40;
    ReadFile(New, 0);
    Streams = Other;
    Need(NT_SUCCESS(NtfsMasterFileTableGetFileRecordFromQuery(NtfsVolumeGetMft(Volume), Path, &File)), "open k");
    Check(Same(File, Other, Long) ? STATUS_SUCCESS : STATUS_FILE_CORRUPT_ERROR, Shape, Other, "not as it was grown");
    Check(Same(File, Stream, Again) ? STATUS_SUCCESS : STATUS_FILE_CORRUPT_ERROR, Shape, Stream, "not as it was made again");
    for (unsigned Index = Stream + 1; Index < Other; Index++)
        Check(Same(File, Index, StreamData(Shape, Index)) ? STATUS_SUCCESS : STATUS_FILE_CORRUPT_ERROR, Shape, Index,
              "damaged by going on");
    Check(NtfsFileRecordSetFileDataSize(File, TypeData, StreamName(Other, Name), Data.size()), Shape, Other, "not cut");
    Check(NtfsFileRecordDeleteNamedDataStream(File, StreamName(Stream, Name)), Shape, Stream, "not deleted again");
    NtfsFileRecordDestroy(File);
    Check(NtfsMasterFileTableDeleteFile(NtfsVolumeGetMft(Volume), NewPath, 2, FALSE), New, 0, "not deleted");
    Remount();
    Need(NT_SUCCESS(NtfsMasterFileTableGetFileRecordFromQuery(NtfsVolumeGetMft(Volume), Path, &File)), "open k");
    Check(Same(File, Other, Data) ? STATUS_SUCCESS : STATUS_FILE_CORRUPT_ERROR, Shape, Other, "not as it was cut");
    NtfsFileRecordDestroy(File);
}

/* A deletion that cannot write leaves the stream whole or gone, and every other stream as it was. */
static void
RefuseWrites(const char* Image)
{
    static const Shape Shape = { 'k', 1, 65536, 118, false };
    WCHAR RootPath[] = {'\\', 0}, Path[] = {'\\', 'k', 0}, Name[4];
    PNtfsFileRecord Root = nullptr, File = nullptr;
    unsigned Write = 1;
    Leftovers All = {};

    Need(NT_SUCCESS(NtfsMasterFileTableGetFileRecordFromQuery(NtfsVolumeGetMft(Volume), RootPath, &Root)), "root");
    MakeFile(Root, Shape);
    NtfsFileRecordDestroy(Root);
    Remount();
    FindBaseRecord(Image, "k", 1);
    Check(CheckVolume().Total() == 0 ? STATUS_SUCCESS : STATUS_FILE_CORRUPT_ERROR, Shape, 0, "errors before a refusal");
    for (unsigned Stream = 1; Stream <= Streams; Stream++)
    {
        std::vector<UCHAR> Read(65537);
        unsigned Kept = 0, Refused;
        ULONG Left = (ULONG)Read.size();
        NTSTATUS Status, Found;

        Need(NT_SUCCESS(NtfsMasterFileTableGetFileRecordFromQuery(NtfsVolumeGetMft(Volume), Path, &File)), "open k");
        Switched = false;
        Last = NothingRefused;
        WritesLeft = Write;
        Status = NtfsFileRecordDeleteNamedDataStream(File, StreamName(Stream, Name));
        Refused = WritesLeft == 0;
        WritesLeft = 0;
        NtfsFileRecordDestroy(File);
        Remount();

        File = nullptr;
        Need(NT_SUCCESS(NtfsMasterFileTableGetFileRecordFromQuery(NtfsVolumeGetMft(Volume), Path, &File)), "open k");
        Found = NtfsFileRecordCopyData(File, TypeData, Name, Read.data(), &Left, 0);
        if (NT_SUCCESS(Found) && Left != Read.size() - StreamSize(Shape, Stream))
            Found = STATUS_FILE_CORRUPT_ERROR;
        Check(Found == STATUS_NOT_FOUND || (Refused && !NT_SUCCESS(Status)) ? STATUS_SUCCESS : STATUS_FILE_CORRUPT_ERROR,
              Shape, Stream, "kept after a deletion that succeeded");
        Check(Found == STATUS_NOT_FOUND ? STATUS_SUCCESS : Found, Shape, Stream, "damaged by a refused deletion");
        for (unsigned Other = Stream + 1; Other <= Streams; Other++)
        {
            std::vector<UCHAR> Data = StreamData(Shape, Other);

            Left = (ULONG)Read.size();
            if (NT_SUCCESS(NtfsFileRecordCopyData(File, TypeData, StreamName(Other, Name), Read.data(), &Left, 0)) &&
                Left == Read.size() - Data.size() && !std::memcmp(Read.data(), Data.data(), Data.size()))
            {
                Kept++;
            }
        }
        NtfsFileRecordDestroy(File);
        Check(Kept == Streams - Stream ? STATUS_SUCCESS : STATUS_FILE_CORRUPT_ERROR, Shape, Stream,
              "other streams damaged by a refused deletion");
        {
            const Leftovers Found = CheckVolume();
            NtfsCheckResult Result;
            bool Allowed = Found.Total() == 0;

            /* Only the clean-up that was refused may stay undone. */
            if (Last == RefusedRecord)
                Allowed = Allowed || (Found.Total() == 1 && Found.UnlistedAttributes);
            else if (Last == RefusedBitmap)
                Allowed = Allowed || (Found.Total() == 1 && (Found.LostClusters || Found.UnusedRecords));
            Check(Allowed ? STATUS_SUCCESS : STATUS_FILE_CORRUPT_ERROR, Shape, Stream, "more than one leftover");
            All.LostClusters += Found.LostClusters;
            All.UnlistedAttributes += Found.UnlistedAttributes;
            All.UnusedRecords += Found.UnusedRecords;
            if (Found.Total())
            {
                GoOn(Shape, Stream);
                Leftovers Later = CheckVolume();
                Check(Later.Other == 0 && Later.LostClusters <= Found.LostClusters &&
                          Later.UnlistedAttributes <= Found.UnlistedAttributes && Later.UnusedRecords <= Found.UnusedRecords
                          ? STATUS_SUCCESS : STATUS_FILE_CORRUPT_ERROR,
                      Shape, Stream, "a leftover became an error");
                Need(NT_SUCCESS(NtfsVolumeCheck(Volume, TRUE, nullptr, nullptr, &Result)), "repair the volume");
                Remount();
                Check(CheckVolume().Total() == 0 ? STATUS_SUCCESS : STATUS_FILE_CORRUPT_ERROR, Shape, Stream, "not repaired");
            }
        }
        if (!Refused)
            break;
        Write++;
    }
    Check(Write > 1 ? STATUS_SUCCESS : STATUS_FILE_CORRUPT_ERROR, Shape, 0, "no write was refused");
    std::printf("many_streams: %u writes refused, left behind: %u lost clusters, %u unlisted attributes, %u unused records\n",
                Write - 1, All.LostClusters, All.UnlistedAttributes, All.UnusedRecords);
}

static PNtfsFileRecord
Open(PWSTR Path)
{
    PNtfsFileRecord File = nullptr;

    Need(NT_SUCCESS(NtfsMasterFileTableGetFileRecordFromQuery(NtfsVolumeGetMft(Volume), Path, &File)), "open a file");
    return File;
}

static void
MakeBareFile(const Shape& Shape)
{
    WCHAR RootPath[] = {'\\', 0};
    const unsigned Wanted = Streams;
    PNtfsFileRecord Root = Open(RootPath);

    Streams = 0;
    MakeFile(Root, Shape);
    Streams = Wanted;
    NtfsFileRecordDestroy(Root);
    Remount();
}

/* A file gets its attribute list while the writes are refused one after the other: no stream of before is lost. */
static void
RefuseCreation(const Shape& Shape)
{
    WCHAR Path[] = {'\\', (WCHAR)Shape.Name, 0}, Name[4];
    const unsigned Before = Checks;
    bool Refused = true;

    for (unsigned Write = 1; Refused; Write++)
    {
        PNtfsFileRecord File;
        unsigned Stream;

        MakeBareFile(Shape);
        File = Open(Path);
        WritesLeft = Write;
        for (Stream = 1; Stream <= Streams; Stream++)
        {
            std::vector<UCHAR> Data = StreamData(Shape, Stream);

            if (!NT_SUCCESS(NtfsFileRecordCreateNamedDataStream(File, StreamName(Stream, Name))) ||
                !NT_SUCCESS(WriteStream(File, Stream, Data, Data.size())))
            {
                break;
            }
        }
        Refused = WritesLeft == 0;
        WritesLeft = 0;
        NtfsFileRecordDestroy(File);
        Remount();

        Check(Refused || Stream > Streams ? STATUS_SUCCESS : STATUS_FILE_CORRUPT_ERROR, Shape, Stream, "stopped on its own");
        File = Open(Path);
        for (unsigned Index = 0; Index < Stream; Index++)
        {
            Check(Same(File, Index, StreamData(Shape, Index)) ? STATUS_SUCCESS : STATUS_FILE_CORRUPT_ERROR, Shape, Index,
                  "lost to a refused write");
        }
        NtfsFileRecordDestroy(File);
        Check(CheckVolume().Other == 0 ? STATUS_SUCCESS : STATUS_FILE_CORRUPT_ERROR, Shape, Stream,
              "errors after a refused write");
        Check(NtfsMasterFileTableDeleteFile(NtfsVolumeGetMft(Volume), Path, 2, FALSE), Shape, 0, "not deleted");
        Remount();
    }
    std::printf("many_streams: file %c: %u checks of refused writes\n", Shape.Name, Checks - Before);
}

static std::vector<UCHAR>
ReadEas(PNtfsFileRecord File)
{
    std::vector<UCHAR> Data(4096);
    ULONG Length = (ULONG)Data.size();

    if (!NT_SUCCESS(NtfsFileRecordReadExtendedAttributes(File, Data.data(), &Length, nullptr)))
        Length = 0;
    Data.resize(Length);
    return Data;
}

/* Long names fill the record of a file without named streams, so its extended attributes or its clusters move. */
static void
RefuseNames(const Shape& Shape, unsigned EaBytes)
{
    WCHAR Path[] = {'\\', (WCHAR)Shape.Name, 0};
    const unsigned Before = Checks, Names = 6;
    const std::vector<UCHAR> Value(EaBytes, 0x5a);
    bool Refused = true;

    for (unsigned Write = 1; Refused; Write++)
    {
        std::vector<UCHAR> Eas;
        PNtfsFileRecord File;
        unsigned Made;
        WCHAR Link[202] = {'\\'};

        for (unsigned Index = 1; Index < 201; Index++)
            Link[Index] = (WCHAR)('A' + Index % 26);
        MakeBareFile(Shape);
        File = Open(Path);
        if (EaBytes)
        {
            const NtfsExtendedAttributeUpdate Update = { NTFS_EA_UPDATE_SET, 0, 4, (UINT16)EaBytes,
                                                         (const UCHAR*)"NAME", Value.data() };

            Check(NtfsFileRecordUpdateExtendedAttributes(File, &Update, 1), Shape, 0, "no extended attribute");
            Eas = ReadEas(File);
            Check(Eas.size() > EaBytes ? STATUS_SUCCESS : STATUS_FILE_CORRUPT_ERROR, Shape, 0, "extended attribute not read");
        }
        NtfsFileRecordDestroy(File);

        WritesLeft = Write;
        for (Made = 0; Made < Names; Made++)
        {
            Link[1] = (WCHAR)('0' + Made);
            if (!NT_SUCCESS(NtfsMasterFileTableCreateHardLink(NtfsVolumeGetMft(Volume), Path, 2, Link, 201)))
                break;
        }
        Refused = WritesLeft == 0;
        WritesLeft = 0;
        Remount();

        Check(Refused || Made == Names ? STATUS_SUCCESS : STATUS_FILE_CORRUPT_ERROR, Shape, Made, "names stopped on their own");
        File = Open(Path);
        Check(Same(File, 0, StreamData(Shape, 0)) ? STATUS_SUCCESS : STATUS_FILE_CORRUPT_ERROR, Shape, Made,
              "data lost to a refused name");
        Check(!EaBytes || ReadEas(File) == Eas ? STATUS_SUCCESS : STATUS_FILE_CORRUPT_ERROR, Shape, Made,
              "extended attribute lost to a refused name");
        NtfsFileRecordDestroy(File);
        for (unsigned Index = 0; Index < Made; Index++)
        {
            Link[1] = (WCHAR)('0' + Index);
            Check(NtfsMasterFileTableDeleteFile(NtfsVolumeGetMft(Volume), Link, 201, FALSE), Shape, Index, "name lost");
        }
        (void)NtfsMasterFileTableDeleteFile(NtfsVolumeGetMft(Volume), Link, 201, FALSE);
        Check(NtfsMasterFileTableDeleteFile(NtfsVolumeGetMft(Volume), Path, 2, FALSE), Shape, 0, "not deleted");
        Remount();
    }
    std::printf("many_streams: file %c: %u checks of refused names\n", Shape.Name, Checks - Before);
}

int
main(int argc, char** argv)
{
    WCHAR RootPath[] = {'\\', 0};
    PNtfsFileRecord Root = nullptr;
    ULONG Sector;

    Need(argc == 2, "usage: many_streams <image>");
    Need(NT_SUCCESS(NtfsDiskInitializeLinuxWritable(argv[1], &Sector)), "open the image for writing");
    Mount();
    Need(NT_SUCCESS(NtfsMasterFileTableGetFileRecordFromQuery(NtfsVolumeGetMft(Volume), RootPath, &Root)), "root");
    for (const Shape& Shape : Shapes)
        MakeFile(Root, Shape);
    NtfsFileRecordDestroy(Root);
    Remount();
    for (const Shape& Shape : Shapes)
        ReadFile(Shape, 0);
    for (unsigned Step = 2; Step != 0; Step--)
    {
        for (const Shape& Shape : Shapes)
            DeleteStreams(Shape, Step);
        Remount();
        for (const Shape& Shape : Shapes)
            ReadFile(Shape, Step);
    }
    RefuseWrites(argv[1]);
    Streams = 12;
    for (const Shape& Shape : { ::Shape{ 'p', 1, 0, 118, false }, ::Shape{ 'q', 300, 65536, 120, false },
                                ::Shape{ 'r', 65536, 0, 20, false }, ::Shape{ 's', 1, 9000, 9000, false } })
    {
        RefuseCreation(Shape);
    }
    RefuseNames({ 't', 20, 0, 0, false }, 200);
    RefuseNames({ 'u', 65536, 0, 0, false }, 0);
    NtfsVolumeDestroy(Volume);

    std::printf("many_streams: %u checks, %u failures\n", Checks, Failures);
    return Failures ? 1 : 0;
}
