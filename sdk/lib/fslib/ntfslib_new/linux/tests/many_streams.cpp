/*
 * PROJECT:     LiberNT NTFS tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A file takes any number of named streams of any size, and loses them again
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>
#include <cerrno>
#include <sys/syscall.h>
#include <unistd.h>
#include <ntfs_linux.h>

static const unsigned Streams = 100;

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

/* Takes the place of the C library's: the write WritesLeft counts down to is refused. */
extern "C" ssize_t
pwrite64(int File, const void* Buffer, size_t Length, off64_t Offset)
{
    if (WritesLeft && --WritesLeft == 0)
    {
        errno = EIO;
        return -1;
    }
    return syscall(SYS_pwrite64, File, Buffer, Length, Offset);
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

/* A deletion that cannot write leaves the stream whole or gone, and every other stream as it was. */
static void
RefuseWrites(void)
{
    static const Shape Shape = { 'k', 1, 65536, 118, false };
    WCHAR RootPath[] = {'\\', 0}, Path[] = {'\\', 'k', 0}, Name[4];
    PNtfsFileRecord Root = nullptr, File = nullptr;
    unsigned Write = 1;

    Need(NT_SUCCESS(NtfsMasterFileTableGetFileRecordFromQuery(NtfsVolumeGetMft(Volume), RootPath, &Root)), "root");
    MakeFile(Root, Shape);
    NtfsFileRecordDestroy(Root);
    for (unsigned Stream = 1; Stream <= Streams; Stream++)
    {
        std::vector<UCHAR> Read(65537);
        unsigned Kept = 0, Refused;
        ULONG Left = (ULONG)Read.size();
        NTSTATUS Status, Found;

        Need(NT_SUCCESS(NtfsMasterFileTableGetFileRecordFromQuery(NtfsVolumeGetMft(Volume), Path, &File)), "open k");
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
        if (!Refused)
            break;
        Write++;
    }
    Check(Write > 1 ? STATUS_SUCCESS : STATUS_FILE_CORRUPT_ERROR, Shape, 0, "no write was refused");
    std::printf("many_streams: %u writes refused\n", Write - 1);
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
    RefuseWrites();
    NtfsVolumeDestroy(Volume);

    std::printf("many_streams: %u checks, %u failures\n", Checks, Failures);
    return Failures ? 1 : 0;
}
