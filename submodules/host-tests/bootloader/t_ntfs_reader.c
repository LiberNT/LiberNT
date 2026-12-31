/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     The boot loader's NTFS reader on sound, unusual and hostile volumes
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <signal.h>
#include <stdio.h>
#include <unistd.h>

#include <bl.h>
#include "ntfsread.h"

#define IMAGE_SIZE     (512 * 1024)
#define MFT_CLUSTER    4
#define MIRROR_CLUSTER 60
#define DATA_CLUSTER   70
#define INDEX_CLUSTER  80
#define RECORDS        11
#define FILE_RECORD    6
#define EXTRA_RECORD   7
#define UPCASE_RECORD  10
#define UPCASE_SIZE    (0x10000 * sizeof(WCHAR))
#define INDEX_SIZE     4096
#define FIRST_ATTR     0x48
#define END_OF_VOLUME  0x7FFFFF

#define TYPE_LIST      0x20
#define TYPE_DATA      0x80
#define TYPE_ROOT      0x90
#define TYPE_BLOCKS    0xA0

static UCHAR Image[IMAGE_SIZE];
static UCHAR Pristine[IMAGE_SIZE];
static ULONG Cluster, RecordSize, Stride;
static long Allocations;
static int Checks, Failures;
static BOOLEAN CdfsImageFileSeen;
static ULONGLONG CdfsImageFileSize;
static UCHAR CdfsImageFileData[16];
static ULONGLONG FailReadOffset;
static ULONG FailReadCount;
static SIZE_T FailAllocationSize;
static ULONG FailAllocationCount;

#define CHECK(Condition, ...) \
    do { Checks++; if (!(Condition)) { printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); Failures++; } } while (0)

BOOLEAN DkRead(PDK_DEVICE Device, ULONGLONG Offset, ULONG Length, PVOID Buffer)
{
    if (FailReadCount != 0 && Offset == FailReadOffset)
    {
        FailReadCount--;
        return FALSE;
    }
    if (Offset > Device->Length || Length > Device->Length - Offset)
        return FALSE;
    memcpy(Buffer, Device->Memory + Device->Offset + Offset, Length);
    return TRUE;
}

PVOID FwAllocate(SIZE_T Size)
{
    if (FailAllocationCount != 0 && Size == FailAllocationSize)
    {
        FailAllocationCount--;
        return NULL;
    }
    Allocations++;
    return memset(malloc(Size ? Size : 1), 0xA5, Size ? Size : 1);
}
VOID FwFree(PVOID Memory) { Allocations--; free(Memory); }
PVOID FwAllocatePages(SIZE_T Size) { return FwAllocate(Size); }
VOID FwFreePages(PVOID Memory, SIZE_T Size) { (void)Size; FwFree(Memory); }
BOOLEAN ExFatMount(PDK_DEVICE Device) { (void)Device; return FALSE; }
BOOLEAN CdfsMount(PDK_DEVICE Device) { (void)Device; return FALSE; }
BOOLEAN CdfsMountFile(PVOID File, ULONGLONG Size)
{
    CdfsImageFileSeen = TRUE;
    CdfsImageFileSize = Size;
    if (Size <= sizeof(CdfsImageFileData))
        (void)FsReadFileAt(File, 0, CdfsImageFileData, (ULONG)Size);
    return FALSE;
}
BOOLEAN ExFatIsExFat(VOID) { return FALSE; }
PVOID ExFatReadFile(PCSTR Path, PULONG Size) { (void)Path; *Size = 0; return NULL; }
PVOID CdfsReadFile(PCSTR Path, PULONG Size) { (void)Path; *Size = 0; return NULL; }
PVOID FwReadBootFile(PCWSTR Path, PULONG Size) { (void)Path; *Size = 0; return NULL; }

static void Put(PUCHAR At, ULONGLONG Value, unsigned Width)
{
    for (; Width != 0; Width--, Value >>= 8)
        *At++ = (UCHAR)Value;
}

static ULONG Round8(ULONG Value) { return (Value + 7) & ~7U; }
static PUCHAR Record(unsigned Number) { return Image + MFT_CLUSTER * Cluster + Number * RecordSize; }

static void StartRecord(unsigned Number, unsigned Base)
{
    PUCHAR R = Record(Number);

    memset(R, 0, RecordSize);
    memcpy(R, "FILE", 4);
    Put(R + 0x04, 0x30, 2);
    Put(R + 0x06, RecordSize / Stride + 1, 2);
    Put(R + 0x10, Number + 1, 2);
    Put(R + 0x14, FIRST_ATTR, 2);
    Put(R + 0x16, 1, 2);
    if (Base)
        Put(R + 0x20, Base | ((ULONGLONG)(Base + 1) << 48), 8);
    Put(R + FIRST_ATTR, 0xFFFFFFFF, 4);
}

static void Protect(PUCHAR Block, ULONG Size)
{
    ULONG Table = Block[4] | (Block[5] << 8), i;

    Put(Block + Table, 0x77, 2);
    for (i = 1; i <= Size / Stride; i++)
    {
        memcpy(Block + Table + i * 2, Block + i * Stride - 2, 2);
        Put(Block + i * Stride - 2, 0x77, 2);
    }
}

static PUCHAR LastAttribute(unsigned Number)
{
    PUCHAR A = Record(Number) + FIRST_ATTR;

    while (A[0] != 0xFF)
        A += A[4] | (A[5] << 8);
    return A;
}

static void FinishAttribute(PUCHAR A, ULONG Type, const char* Name, ULONG NameOffset, ULONG Length, unsigned Instance)
{
    ULONG i;

    Put(A, Type, 4);
    Put(A + 4, Length, 4);
    A[9] = (UCHAR)strlen(Name);
    Put(A + 10, NameOffset, 2);
    Put(A + 14, Instance, 2);
    for (i = 0; Name[i]; i++)
        Put(A + NameOffset + i * 2, (UCHAR)Name[i], 2);
    Put(A + Length, 0xFFFFFFFF, 4);
}

static PUCHAR AddResident(unsigned Number, ULONG Type, const char* Name, const void* Value, ULONG Size)
{
    PUCHAR A = LastAttribute(Number);
    ULONG At = Round8(0x18 + (ULONG)strlen(Name) * 2);

    memset(A, 0, At);
    Put(A + 0x10, Size, 4);
    Put(A + 0x14, At, 2);
    memcpy(A + At, Value, Size);
    FinishAttribute(A, Type, Name, 0x18, Round8(At + Size), 0);
    return A;
}

typedef struct { ULONG Count; LONG Lcn; } RUN;

static PUCHAR AddMapped(unsigned Number, ULONG Type, const char* Name, ULONG Vcn, const RUN* Runs, ULONGLONG Size, ULONGLONG Valid, unsigned Instance)
{
    PUCHAR A = LastAttribute(Number);
    ULONG Start = Round8(0x40 + (ULONG)strlen(Name) * 2), At = Start, Clusters = 0;
    LONG Previous = 0;

    memset(A, 0, At);
    A[8] = 1;
    for (; Runs->Count; Runs++)
    {
        A[At++] = Runs->Lcn < 0 ? 0x02 : 0x32;
        Put(A + At, Runs->Count, 2);
        At += 2;
        if (Runs->Lcn >= 0)
        {
            Put(A + At, (ULONGLONG)(LONGLONG)(Runs->Lcn - Previous), 3);
            At += 3;
            Previous = Runs->Lcn;
        }
        Clusters += Runs->Count;
    }
    A[At++] = 0;
    Put(A + 0x10, Vcn, 8);
    Put(A + 0x18, (ULONGLONG)Vcn + Clusters - 1, 8);
    Put(A + 0x20, Start, 2);
    if (Vcn == 0)
    {
        Put(A + 0x28, (ULONGLONG)Clusters * Cluster, 8);
        Put(A + 0x30, Size, 8);
        Put(A + 0x38, Valid, 8);
    }
    FinishAttribute(A, Type, Name, 0x40, Round8(At), Instance);
    return A;
}

static ULONG AddListed(PUCHAR Out, ULONG Type, ULONG Vcn, unsigned Number, unsigned Instance)
{
    memset(Out, 0, 0x20);
    Put(Out, Type, 4);
    Put(Out + 4, 0x20, 2);
    Out[7] = 0x1A;
    Put(Out + 8, Vcn, 8);
    Put(Out + 0x10, Number | ((ULONGLONG)(Number + 1) << 48), 8);
    Put(Out + 0x18, Instance, 2);
    return 0x20;
}

/* Name NULL writes the end entry; Child -1 writes no child */
static ULONG AddEntry(PUCHAR Out, const char* Name, unsigned Number, LONGLONG Child)
{
    ULONG Key = Name ? 0x42 + (ULONG)strlen(Name) * 2 : 0, Length = Round8(0x10 + Key) + (Child >= 0 ? 8 : 0), i;

    memset(Out, 0, Length);
    if (Name)
        Put(Out, Number | ((ULONGLONG)(Number + 1) << 48), 8);
    Put(Out + 8, Length, 2);
    Put(Out + 10, Key, 2);
    Put(Out + 12, (Child >= 0 ? 1 : 0) | (Name ? 0 : 2), 2);
    for (i = 0; Name && Name[i]; i++)
        Put(Out + 0x52 + i * 2, (UCHAR)Name[i], 2);
    if (Name)
        Out[0x50] = (UCHAR)i;
    if (Child >= 0)
        Put(Out + Length - 8, (ULONGLONG)Child, 8);
    return Length;
}

static ULONG AddWideEntry(PUCHAR Out, PCWSTR Name, unsigned Number, LONGLONG Child)
{
    ULONG Chars = 0, Key, Length, i;

    if (Name)
        while (Name[Chars] != UNICODE_NULL)
            Chars++;
    Key = Name ? 0x42 + Chars * 2 : 0;
    Length = Round8(0x10 + Key) + (Child >= 0 ? 8 : 0);
    memset(Out, 0, Length);
    if (Name)
        Put(Out, Number | ((ULONGLONG)(Number + 1) << 48), 8);
    Put(Out + 8, Length, 2);
    Put(Out + 10, Key, 2);
    Put(Out + 12, (Child >= 0 ? 1 : 0) | (Name ? 0 : 2), 2);
    for (i = 0; Name && Name[i] != UNICODE_NULL; i++)
        Put(Out + 0x52 + i * 2, Name[i], 2);
    if (Name)
        Out[0x50] = (UCHAR)i;
    if (Child >= 0)
        Put(Out + Length - 8, (ULONGLONG)Child, 8);
    return Length;
}

static ULONG IndexUnit(void) { return INDEX_SIZE < Cluster ? 512 : Cluster; }

static void SetRoot(const UCHAR* Entries, ULONG Length)
{
    UCHAR Root[512] = {0};

    Put(Root, 0x30, 4);
    Put(Root + 4, 1, 4);
    Put(Root + 8, INDEX_SIZE, 4);
    Root[12] = (UCHAR)(INDEX_SIZE / IndexUnit());
    Put(Root + 0x10, 0x10, 4);
    Put(Root + 0x14, 0x10 + Length, 4);
    Put(Root + 0x18, 0x10 + Length, 4);
    memcpy(Root + 0x20, Entries, Length);
    StartRecord(5, 0);
    AddResident(5, TYPE_ROOT, "$I30", Root, 0x20 + Length);
}

static void SetBlock(ULONG Index, const UCHAR* Entries, ULONG Length)
{
    PUCHAR B = Image + INDEX_CLUSTER * Cluster + Index * INDEX_SIZE;

    memset(B, 0, INDEX_SIZE);
    memcpy(B, "INDX", 4);
    Put(B + 4, 0x28, 2);
    Put(B + 6, INDEX_SIZE / Stride + 1, 2);
    Put(B + 0x10, (ULONGLONG)Index * INDEX_SIZE / IndexUnit(), 8);
    Put(B + 0x18, 0x40, 4);
    Put(B + 0x1C, 0x40 + Length, 4);
    Put(B + 0x20, INDEX_SIZE - 0x18, 4);
    memcpy(B + 0x58, Entries, Length);
    Protect(B, INDEX_SIZE);
}

/* A root directory naming "x" (FILE_RECORD), whose stream each case adds; records stay unprotected until Seal */
static void Begin(ULONG Sector, ULONG ClusterSize, ULONG RecordBytes, ULONG StrideBytes)
{
    UCHAR Entries[256];
    RUN UpCaseRuns[2];
    ULONG Length, i, UpCaseCluster;

    Cluster = ClusterSize;
    RecordSize = RecordBytes;
    Stride = StrideBytes;
    UpCaseCluster = (IMAGE_SIZE - UPCASE_SIZE) / Cluster;
    memset(Image, 0, sizeof(Image));
    memcpy(Image + 3, "NTFS    ", 8);
    Put(Image + 0x0B, Sector, 2);
    Image[0x0D] = (UCHAR)(Cluster / Sector);
    Put(Image + 0x30, MFT_CLUSTER, 8);
    Put(Image + 0x38, MIRROR_CLUSTER, 8);
    Image[0x40] = (UCHAR)-__builtin_ctz(RecordSize);
    Image[0x44] = Cluster > INDEX_SIZE ? (UCHAR)-__builtin_ctz(INDEX_SIZE) : (UCHAR)(INDEX_SIZE / Cluster);
    Put(Image + 0x1FE, 0xAA55, 2);

    for (i = 0; i < RECORDS; i++)
        StartRecord(i, 0);
    for (i = 0; i < 0x10000; i++)
    {
        ULONG Upper = i;

        if (i >= 'a' && i <= 'z')
            Upper = i - ('a' - 'A');
        else if (i == 0x00E9)
            Upper = 0x00C9;
        Put(Image + IMAGE_SIZE - UPCASE_SIZE + i * 2, Upper, 2);
    }
    UpCaseRuns[0].Count = UPCASE_SIZE / Cluster;
    UpCaseRuns[0].Lcn = (LONG)UpCaseCluster;
    UpCaseRuns[1].Count = 0;
    UpCaseRuns[1].Lcn = 0;
    AddMapped(UPCASE_RECORD, TYPE_DATA, "", 0, UpCaseRuns, UPCASE_SIZE, UPCASE_SIZE, 0);
    Length = AddEntry(Entries, "x", FILE_RECORD, -1);
    Length += AddEntry(Entries + Length, NULL, 0, -1);
    SetRoot(Entries, Length);
}

static void MapMft(void)
{
    RUN Runs[] = {{RECORDS * RecordSize / Cluster, MFT_CLUSTER}, {0, 0}};

    AddMapped(0, TYPE_DATA, "", 0, Runs, RECORDS * RecordSize, RECORDS * RecordSize, 0);
}

static void Seal(void)
{
    ULONG i;

    for (i = 0; i < RECORDS; i++)
        Protect(Record(i), RecordSize);
    memcpy(Image + MIRROR_CLUSTER * Cluster, Record(0), RecordSize);
}

static PNR_VOLUME Mount(void)
{
    DK_DEVICE Device = {Image, 0, IMAGE_SIZE, 512};

    return NrMountVolume(&Device);
}

static PVOID Load(PCSTR Path, PULONG Size)
{
    PNR_VOLUME Volume = Mount();
    PVOID Data;

    *Size = 0;
    if (!Volume)
        return NULL;
    Data = NrLoadPath(Volume, Path, Size);
    NrReleaseVolume(Volume);
    return Data;
}

static PVOID LoadWide(PCWSTR Path, PULONG Size)
{
    DK_DEVICE Device = {Image, 0, IMAGE_SIZE, 512, NULL};

    return FsReadFile(&Device, Path, Size);
}

static void Expect(PCSTR Path, const void* Wanted, ULONG WantedSize, PCSTR What)
{
    ULONG Size;
    PVOID Data = Load(Path, &Size);

    if (Wanted)
        CHECK(Data && Size == WantedSize && memcmp(Data, Wanted, Size) == 0, "%s: not read", What);
    else
        CHECK(!Data && Size == 0, "%s: accepted", What);
    if (Data)
        FwFreePages(Data, Size);
    CHECK(Allocations == 0, "%s: %ld allocations left", What, Allocations);
    Allocations = 0;
}

static void Fill(ULONG FirstCluster, ULONG Count, UCHAR Seed)
{
    ULONG i;

    for (i = 0; i < Count * Cluster; i++)
        Image[FirstCluster * Cluster + i] = (UCHAR)(Seed + i * 7 + i / 251);
}

static void Simple(void)
{
    Begin(512, 512, 1024, 512);
    MapMft();
    AddResident(FILE_RECORD, TYPE_DATA, "", "hello", 5);
}

static void Geometry(void)
{
    static const struct { ULONG Sector, Cluster, Record, Stride; } Shapes[] =
    {
        {512, 512, 1024, 512}, {512, 4096, 1024, 512}, {512, 1024, 4096, 512}, {4096, 4096, 4096, 4096}, {4096, 4096, 4096, 512},
    };
    ULONG i;

    for (i = 0; i < sizeof(Shapes) / sizeof(Shapes[0]); i++)
    {
        Begin(Shapes[i].Sector, Shapes[i].Cluster, Shapes[i].Record, Shapes[i].Stride);
        if (RECORDS * RecordSize % Cluster != 0)
        {
            RUN Runs[] = {{RECORDS * RecordSize / Cluster + 1, MFT_CLUSTER}, {0, 0}};
            AddMapped(0, TYPE_DATA, "", 0, Runs, RECORDS * RecordSize, RECORDS * RecordSize, 0);
        }
        else
        {
            MapMft();
        }
        AddResident(FILE_RECORD, TYPE_DATA, "", "hello", 5);
        Seal();
        Expect("\\x", "hello", 5, "a small file");
        Expect("//X", "hello", 5, "another case and separator");
        Expect("\\xx", NULL, 0, "a longer name");
        Expect("\\", NULL, 0, "a directory");
        Expect("\\x\\x", NULL, 0, "a file used as a directory");
    }
}

static void Extents(void)
{
    static const RUN Runs[] = {{2, DATA_CLUSTER + 4}, {1, DATA_CLUSTER}, {3, -1}, {2, DATA_CLUSTER + 1}, {0, 0}};
    static UCHAR Wanted[8 * 512], Got[8 * 512];
    ULONGLONG Size;
    PNR_VOLUME Volume;
    PNR_STREAM Stream;
    ULONG Offset, Length;
    int Wrong = 0;

    Simple();
    StartRecord(FILE_RECORD, 0);
    AddMapped(FILE_RECORD, TYPE_DATA, "", 0, Runs, sizeof(Wanted) - 100, 7 * 512 + 9, 0);
    Fill(DATA_CLUSTER, 8, 3);
    memcpy(Wanted, Image + (DATA_CLUSTER + 4) * 512, 1024);
    memcpy(Wanted + 1024, Image + DATA_CLUSTER * 512, 512);
    memcpy(Wanted + 6 * 512, Image + (DATA_CLUSTER + 1) * 512, 512 + 9);
    Seal();
    Expect("\\x", Wanted, sizeof(Wanted) - 100, "backward runs, a hole and an unwritten tail");

    Volume = Mount();
    Stream = Volume ? NrOpenPath(Volume, "\\x", &Size) : NULL;
    CHECK(Stream && Size == sizeof(Wanted) - 100, "the file did not open");
    if (Stream)
    {
        NrReleaseVolume(Volume);
        for (Offset = 0; Offset <= Size; Offset += 61)
        {
            for (Length = 0; Length <= Size - Offset; Length += 97)
                Wrong += !NrReadStream(Stream, Offset, Got, Length) || memcmp(Got, Wanted + Offset, Length) != 0;
        }
        CHECK(Wrong == 0, "%d ranges differ", Wrong);
        CHECK(!NrReadStream(Stream, Size, Got, 1), "a read past the end succeeded");
        CHECK(!NrReadStream(Stream, ~0ULL, Got, 2), "a wrapping read succeeded");
        CHECK(NrReadStream(Stream, Size, Got, 0), "an empty read at the end failed");
        NrCloseStream(Stream);
    }
    CHECK(Allocations == 0, "%ld allocations left by an open file", Allocations);
}

static void ManyExtents(void)
{
    static UCHAR Wanted[40 * 512];
    RUN Runs[41];
    ULONG i;

    Simple();
    StartRecord(FILE_RECORD, 0);
    Fill(DATA_CLUSTER, 80, 5);
    for (i = 0; i < 40; i++)
    {
        Runs[i].Count = 1;
        Runs[i].Lcn = DATA_CLUSTER + (39 - i) * 2;
        memcpy(Wanted + i * 512, Image + Runs[i].Lcn * 512, 512);
    }
    Runs[40].Count = 0;
    AddMapped(FILE_RECORD, TYPE_DATA, "", 0, Runs, sizeof(Wanted), sizeof(Wanted), 0);
    Seal();
    Expect("\\x", Wanted, sizeof(Wanted), "a stream in 40 pieces");
}

static void UnicodePath(void)
{
    UCHAR Entries[256];
    ULONG Length, Size;
    PVOID Data;
    DK_DEVICE Reset = {NULL, 1, 0, 512, NULL};

    Simple();
    StartRecord(8, 0);
    AddResident(8, TYPE_DATA, "", "unicode", 7);
    StartRecord(9, 0);
    AddResident(9, TYPE_DATA, "", "second", 6);
    Length = AddWideEntry(Entries, L"Caf\u00E9", 8, -1);
    Length += AddWideEntry(Entries + Length, L"Caf\u00D4", 9, -1);
    Length += AddWideEntry(Entries + Length, NULL, 0, -1);
    SetRoot(Entries, Length);
    Seal();

    Data = LoadWide(L"\\caf\u00E9", &Size);
    CHECK(Data && Size == 7 && memcmp(Data, "unicode", 7) == 0,
          "a UTF-16 NTFS path with a non-ASCII name was not read");
    if (Data)
        FwFreePages(Data, Size);
    Data = LoadWide(L"\\Caf\u00D4", &Size);
    CHECK(Data && Size == 6 && memcmp(Data, "second", 6) == 0,
          "an exact later filename was missed after a Unicode collation key");
    if (Data)
        FwFreePages(Data, Size);
    FsReadFile(&Reset, L"", &Size);
    CHECK(Allocations == 0, "%ld allocations left after a Unicode path", Allocations);
}

static void UnicodeUpCaseRetry(void)
{
    UCHAR Entries[256];
    ULONG Length, Size, Failure;
    PVOID Data;
    DK_DEVICE Reset = {NULL, 1, 0, 512, NULL};

    for (Failure = 0; Failure < 2; Failure++)
    {
        Simple();
        StartRecord(8, 0);
        AddResident(8, TYPE_DATA, "", "ascii", 5);
        StartRecord(9, 0);
        AddResident(9, TYPE_DATA, "", "unicode", 7);
        Length = AddWideEntry(Entries, L"ABC", 8, -1);
        Length += AddWideEntry(Entries + Length, L"Caf\u00E9", 9, -1);
        Length += AddWideEntry(Entries + Length, NULL, 0, -1);
        SetRoot(Entries, Length);
        Seal();

        if (Failure == 0)
        {
            FailReadOffset = IMAGE_SIZE - UPCASE_SIZE;
            FailReadCount = 1;
        }
        else
        {
            FailAllocationSize = UPCASE_SIZE;
            FailAllocationCount = 1;
        }

        Data = LoadWide(L"\\ABC", &Size);
        CHECK(Data && Size == 5 && memcmp(Data, "ascii", 5) == 0,
              "an ASCII file failed before a one-time $UpCase failure");
        if (Data)
            FwFreePages(Data, Size);

        Data = LoadWide(L"\\Caf\u00E9", &Size);
        CHECK(!Data && Size == 0, "a one-time $UpCase failure was not reported");
        if (Data)
            FwFreePages(Data, Size);

        Data = LoadWide(L"\\ABC", &Size);
        CHECK(Data && Size == 5 && memcmp(Data, "ascii", 5) == 0,
              "an ASCII lookup remained broken after a one-time $UpCase failure");
        if (Data)
            FwFreePages(Data, Size);

        Data = LoadWide(L"\\Caf\u00E9", &Size);
        CHECK(Data && Size == 7 && memcmp(Data, "unicode", 7) == 0,
              "a later Unicode lookup did not retry loading $UpCase");
        if (Data)
            FwFreePages(Data, Size);

        FsReadFile(&Reset, L"", &Size);
        CHECK(Allocations == 0, "%ld allocations left after a $UpCase retry", Allocations);
        FailReadCount = 0;
        FailAllocationCount = 0;
    }
}

static void UnicodeImagePath(void)
{
    static const UCHAR Expected[] = "unicode";
    ULONG Size;
    DK_DEVICE Device = {Image, 0, IMAGE_SIZE, 512, NULL};
    DK_DEVICE Reset = {NULL, 1, 0, 512, NULL};

    Simple();
    StartRecord(8, 0);
    AddResident(8, TYPE_DATA, "", Expected, sizeof(Expected) - 1);
    {
        UCHAR Entries[256];
        ULONG Length = AddWideEntry(Entries, L"Caf\u00E9", 8, -1);
        Length += AddWideEntry(Entries + Length, NULL, 0, -1);
        SetRoot(Entries, Length);
    }
    Seal();

    CdfsImageFileSeen = FALSE;
    CdfsImageFileSize = 0;
    memset(CdfsImageFileData, 0, sizeof(CdfsImageFileData));
    (void)FsReadImageFile(&Device, L"\\caf\u00E9", L"\\x", &Size);
    CHECK(CdfsImageFileSeen && CdfsImageFileSize == sizeof(Expected) - 1 &&
          memcmp(CdfsImageFileData, Expected, sizeof(Expected) - 1) == 0,
          "a non-ASCII outer image path did not pass its stream to CDFS");
    FsReadFile(&Reset, L"", &Size);
    CHECK(Allocations == 0, "%ld allocations left after a Unicode image path", Allocations);
}

static void SplitStream(ULONG SecondVcn, unsigned Base, unsigned ListedSequence)
{
    static const RUN First[] = {{2, DATA_CLUSTER}, {0, 0}}, Second[] = {{2, DATA_CLUSTER + 5}, {0, 0}};
    UCHAR List[64];
    ULONG Length;

    Simple();
    StartRecord(FILE_RECORD, 0);
    StartRecord(EXTRA_RECORD, Base);
    Length = AddListed(List, TYPE_DATA, 0, FILE_RECORD, 1);
    AddListed(List + Length, TYPE_DATA, SecondVcn, EXTRA_RECORD, 4);
    Put(List + Length + 0x16, ListedSequence, 2);
    AddResident(FILE_RECORD, TYPE_LIST, "", List, 64);
    AddMapped(FILE_RECORD, TYPE_DATA, "", 0, First, 4 * 512, 4 * 512, 1);
    AddMapped(EXTRA_RECORD, TYPE_DATA, "", SecondVcn, Second, 0, 0, 4);
    Fill(DATA_CLUSTER, 8, 9);
    Seal();
}

static void Splits(void)
{
    UCHAR Wanted[4 * 512], List[64];
    RUN First[] = {{12, MFT_CLUSTER}, {0, 0}}, Second[] = {{10, DATA_CLUSTER}, {0, 0}};
    ULONG Length;

    SplitStream(2, FILE_RECORD, EXTRA_RECORD + 1);
    memcpy(Wanted, Image + DATA_CLUSTER * 512, 1024);
    memcpy(Wanted + 1024, Image + (DATA_CLUSTER + 5) * 512, 1024);
    Expect("\\x", Wanted, sizeof(Wanted), "a stream split over two records");
    SplitStream(3, FILE_RECORD, EXTRA_RECORD + 1);
    Expect("\\x", NULL, 0, "a stream with a gap between its parts");
    SplitStream(2, FILE_RECORD + 2, EXTRA_RECORD + 1);
    Expect("\\x", NULL, 0, "a part that belongs to another file");
    SplitStream(2, FILE_RECORD, EXTRA_RECORD + 2);
    Expect("\\x", NULL, 0, "a part in a reused record");

    /* Record 1 is in the first part of the MFT and maps the second part, which holds the file */
    Simple();
    StartRecord(0, 0);
    StartRecord(1, 0);
    Length = AddListed(List, TYPE_DATA, 0, 0, 1);
    AddListed(List + Length, TYPE_DATA, 12, 1, 2);
    AddResident(0, TYPE_LIST, "", List, 64);
    AddMapped(0, TYPE_DATA, "", 0, First, RECORDS * 1024, RECORDS * 1024, 1);
    AddMapped(1, TYPE_DATA, "", 12, Second, 0, 0, 2);
    Seal();
    memcpy(Image + DATA_CLUSTER * 512, Record(FILE_RECORD), 4 * 1024);
    memset(Record(FILE_RECORD), 0, 4 * 1024);
    Expect("\\x", "hello", 5, "a file behind the second part of the MFT");
}

static void Mirror(void)
{
    Simple();
    Seal();
    memset(Record(0), 0, RecordSize);
    Expect("\\x", "hello", 5, "a volume whose first MFT record is lost");
    memset(Image + MIRROR_CLUSTER * Cluster, 0, RecordSize);
    Expect("\\x", NULL, 0, "a volume without an MFT");
}

static void Tree(ULONG ClusterSize)
{
    RUN Runs[] = {{3 * INDEX_SIZE / ClusterSize + (3 * INDEX_SIZE % ClusterSize != 0), INDEX_CLUSTER}, {0, 0}};
    UCHAR Entries[512];
    ULONG Length, Unit;

    Begin(512, ClusterSize, 1024, 512);
    if (ClusterSize == 512)
    {
        MapMft();
    }
    else
    {
        RUN Mft[] = {{RECORDS * 1024 / ClusterSize + 1, MFT_CLUSTER}, {0, 0}};
        AddMapped(0, TYPE_DATA, "", 0, Mft, RECORDS * 1024, RECORDS * 1024, 0);
    }
    AddResident(FILE_RECORD, TYPE_DATA, "", "hello", 5);
    AddResident(EXTRA_RECORD, TYPE_DATA, "", "other", 5);
    Unit = INDEX_SIZE / IndexUnit();

    Length = AddEntry(Entries, "middle", FILE_RECORD, Unit);
    Length += AddEntry(Entries + Length, NULL, 0, 0);
    SetRoot(Entries, Length);
    AddMapped(5, TYPE_BLOCKS, "$I30", 0, Runs, 3 * INDEX_SIZE, 3 * INDEX_SIZE, 0);

    Length = AddEntry(Entries, "Zulu.txt", EXTRA_RECORD, -1);
    Length += AddEntry(Entries + Length, NULL, 0, -1);
    SetBlock(0, Entries, Length);
    Length = AddEntry(Entries, "Beta", EXTRA_RECORD, 2 * Unit);
    Length += AddEntry(Entries + Length, NULL, 0, -1);
    SetBlock(1, Entries, Length);
    Length = AddEntry(Entries, "alpha", EXTRA_RECORD, -1);
    Length += AddEntry(Entries + Length, "ALPHA_2", EXTRA_RECORD, -1);
    Length += AddEntry(Entries + Length, NULL, 0, -1);
    SetBlock(2, Entries, Length);
    Seal();
}

static void Descent(void)
{
    static const ULONG Sizes[] = {512, 4096};
    UCHAR Entries[256];
    ULONG i, Length;

    for (i = 0; i < 2; i++)
    {
        Tree(Sizes[i]);
        Expect("\\MIDDLE", "hello", 5, "a name in the root");
        Expect("\\zulu.TXT", "other", 5, "a name right of the root");
        Expect("\\beta", "other", 5, "a name left of the root");
        Expect("\\Alpha", "other", 5, "a name two levels down");
        Expect("\\alpha_2", "other", 5, "the next name two levels down");
        Expect("\\aardvark", NULL, 0, "a missing first name");
        Expect("\\zz", NULL, 0, "a missing last name");
    }

    Tree(512);
    Length = AddEntry(Entries, NULL, 0, 0);
    SetBlock(0, Entries, Length);
    Expect("\\zulu.txt", NULL, 0, "an index block that is its own child");
    Tree(512);
    Put(Image + INDEX_CLUSTER * Cluster + 0x10, 5, 8);
    Expect("\\zulu.txt", NULL, 0, "an index block that names another place");
}

static void Damage(void)
{
    static const RUN Outside[] = {{1, END_OF_VOLUME}, {0, 0}}, Plain[] = {{1, DATA_CLUSTER}, {0, 0}};
    UCHAR Entries[256];
    ULONG Length;
    PUCHAR A;

    Simple();
    Seal();
    Record(FILE_RECORD)[1022] ^= 1;
    Expect("\\x", NULL, 0, "a torn record");

    Simple();
    Put(Record(FILE_RECORD) + 0x16, 0, 2);
    Seal();
    Expect("\\x", NULL, 0, "a free record");

    Simple();
    Put(Record(FILE_RECORD) + 0x10, 99, 2);
    Seal();
    Expect("\\x", NULL, 0, "a reused record");

    Simple();
    Put(Record(FILE_RECORD) + FIRST_ATTR + 4, 0x10000, 4);
    Seal();
    Expect("\\x", NULL, 0, "an attribute longer than its record");

    Simple();
    Put(Record(FILE_RECORD) + FIRST_ATTR + 0x10, 0x10000, 4);
    Seal();
    Expect("\\x", NULL, 0, "a value longer than its attribute");

    Simple();
    StartRecord(FILE_RECORD, 0);
    AddMapped(FILE_RECORD, TYPE_DATA, "", 0, Outside, 512, 512, 0);
    Seal();
    Expect("\\x", NULL, 0, "a run outside the volume");

    Simple();
    StartRecord(FILE_RECORD, 0);
    AddMapped(FILE_RECORD, TYPE_DATA, "", 0, Plain, 513, 513, 0);
    Seal();
    Expect("\\x", NULL, 0, "a size larger than the mapped clusters");

    Simple();
    StartRecord(FILE_RECORD, 0);
    A = AddMapped(FILE_RECORD, TYPE_DATA, "", 0, Plain, 512, 512, 0);
    Put(A + 0x0C, 1, 2);
    Seal();
    Expect("\\x", NULL, 0, "a compressed stream");

    Simple();
    Length = AddEntry(Entries, "x", FILE_RECORD, -1);
    Length += AddEntry(Entries + Length, NULL, 0, -1);
    Put(Entries + 8, 0, 2);
    SetRoot(Entries, Length);
    Seal();
    Expect("\\y", NULL, 0, "an empty index entry");

    Simple();
    Length = AddEntry(Entries, "x", FILE_RECORD, -1);
    Length += AddEntry(Entries + Length, NULL, 0, -1);
    Entries[0x50] = 255;
    SetRoot(Entries, Length);
    Seal();
    Expect("\\x", NULL, 0, "a name longer than its entry");
}

/* A fixed generator, so every run corrupts the same bytes; the sanitizers are the check */
static void Corruption(void)
{
    static const PCSTR Paths[] = {"\\x", "\\middle", "\\alpha", "\\zulu.txt"};
    ULONG State = 0x4C4E54, Round, Edits, Where, Size, i;
    PVOID Data;
    int Shape;

    for (Shape = 0; Shape < 3; Shape++)
    {
        if (Shape == 0)
            SplitStream(2, FILE_RECORD, EXTRA_RECORD + 1);
        else
            Tree(Shape == 1 ? 512 : 4096);
        memcpy(Pristine, Image, IMAGE_SIZE);

        for (Round = 0; Round < 20000; Round++)
        {
            for (Edits = 1 + Round % 3; Edits != 0; Edits--)
            {
                State = State * 1664525 + 1013904223;
                Where = State >> 8;
                if (Where % 16 == 0)
                    Where = Where / 16 % 0x50;
                else if (Where % 4 == 0 && Shape != 0)
                    Where = INDEX_CLUSTER * Cluster + Where / 16 % 0x180;
                else
                    Where = MFT_CLUSTER * Cluster + (Where / 16 % RECORDS) * RecordSize + Where / 256 % 0x120;
                State = State * 1664525 + 1013904223;
                Image[Where] = (UCHAR)(State >> 24);
            }
            for (i = 0; i < 4; i++)
            {
                Data = Load(Paths[i], &Size);
                if (Data)
                    FwFreePages(Data, Size);
            }
            memcpy(Image, Pristine, IMAGE_SIZE);
        }
    }
    CHECK(Allocations == 0, "%ld allocations left by damaged volumes", Allocations);
}

static void OnAlarm(int Signal)
{
    static const char Message[] = "FAIL: the reader did not return\n";

    (void)Signal;
    if (write(STDOUT_FILENO, Message, sizeof(Message) - 1) < 0)
        _exit(2);
    _exit(1);
}

int main(void)
{
    signal(SIGALRM, OnAlarm);
    alarm(25);

    Geometry();
    Extents();
    ManyExtents();
    UnicodePath();
    UnicodeUpCaseRetry();
    UnicodeImagePath();
    Splits();
    Mirror();
    Descent();
    Damage();
    Corruption();

    printf("ntfs reader: %d checks, %d failures\n", Checks, Failures);
    return Failures != 0;
}
