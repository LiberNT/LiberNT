/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Allocation behind the end of a compressed file
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#include <winioctl.h>

#define UNIT     0x10000
#define RESERVED 0x80000
#define LARGEST  0x100000

static BYTE Data[LARGEST], Actual[LARGEST];

static BOOL
SetAllocation(_In_ HANDLE File, _In_ LONGLONG Size)
{
    FILE_ALLOCATION_INFO Allocation;

    Allocation.AllocationSize.QuadPart = Size;
    return SetFileInformationByHandle(File, FileAllocationInfo, &Allocation, sizeof(Allocation));
}

static BOOL
SetEnd(_In_ HANDLE File, _In_ LONG Size)
{
    return SetFilePointer(File, Size, NULL, FILE_BEGIN) == (DWORD)Size && SetEndOfFile(File);
}

static BOOL
SetFormat(_In_ HANDLE File, _In_ USHORT Format)
{
    DWORD Bytes;

    return DeviceIoControl(File, FSCTL_SET_COMPRESSION, &Format, sizeof(Format), NULL, 0, &Bytes, NULL);
}

static BOOL
Write(_In_ HANDLE File, _In_ DWORD Offset, _In_ DWORD Length)
{
    DWORD Bytes;

    return SetFilePointer(File, Offset, NULL, FILE_BEGIN) == Offset && WriteFile(File, Data + Offset, Length, &Bytes, NULL) &&
           Bytes == Length;
}

static LONGLONG
Allocated(_In_ HANDLE File)
{
    FILE_STANDARD_INFO Info;

    if (!GetFileInformationByHandleEx(File, FileStandardInfo, &Info, sizeof(Info)))
        return -1;
    return Info.AllocationSize.QuadPart;
}

/* the clusters that the file has on the disk */
static LONGLONG
Mapped(_In_ HANDLE File, _In_ DWORD Cluster)
{
    struct { RETRIEVAL_POINTERS_BUFFER Buffer; BYTE More[0x4000]; } Pointers;
    STARTING_VCN_INPUT_BUFFER Start = { { { 0 } } };
    LONGLONG Vcn, Clusters = 0;
    DWORD Bytes, i;

    if (!DeviceIoControl(File, FSCTL_GET_RETRIEVAL_POINTERS, &Start, sizeof(Start), &Pointers, sizeof(Pointers), &Bytes, NULL))
        return GetLastError() == ERROR_HANDLE_EOF ? 0 : -1;
    Vcn = Pointers.Buffer.StartingVcn.QuadPart;
    for (i = 0; i < Pointers.Buffer.ExtentCount; i++)
    {
        if (Pointers.Buffer.Extents[i].Lcn.QuadPart != -1)
            Clusters += Pointers.Buffer.Extents[i].NextVcn.QuadPart - Vcn;
        Vcn = Pointers.Buffer.Extents[i].NextVcn.QuadPart;
    }
    return Clusters * Cluster;
}

/* the first Written bytes and those from Second on come from Data, all others are zero */
static VOID
CheckData(_In_ HANDLE File, _In_ DWORD Size, _In_ DWORD Written, _In_ DWORD Second, _In_ DWORD SecondLength)
{
    LARGE_INTEGER Now = { 0 };
    DWORD Bytes = 0, i;

    ok(GetFileSizeEx(File, &Now) && Now.QuadPart == Size, "size %#I64x, not %#lx\n", Now.QuadPart, Size);
    SetFilePointer(File, 0, NULL, FILE_BEGIN);
    ok(ReadFile(File, Actual, sizeof(Actual), &Bytes, NULL) && Bytes == Size, "read %#lx of %#lx bytes, error %lu\n", Bytes, Size, GetLastError());
    for (i = 0; i < Bytes; i++)
    {
        BYTE Wanted = i < Written || (i >= Second && i - Second < SecondLength) ? Data[i] : 0;

        if (Actual[i] != Wanted)
            break;
    }
    ok(i == Bytes, "byte %#lx is wrong\n", i);
}

/* the reservation is Behind bytes, and the Units with data have at most their full size */
static VOID
CheckAllocated(_In_ HANDLE File, _In_ HANDLE Other, _In_ DWORD Cluster, _In_ LONGLONG Behind, _In_ DWORD Units)
{
    LONGLONG Size = Allocated(File);

    ok(Size >= Behind && Size <= Behind + Units * UNIT, "allocation %#I64x with %#I64x reserved behind %lu units\n", Size, Behind, Units);
    ok(Mapped(File, Cluster) == Size, "%#I64x bytes on the disk, allocation %#I64x\n", Mapped(File, Cluster), Size);
    ok(Allocated(Other) == Size, "another handle has the allocation %#I64x, not %#I64x\n", Allocated(Other), Size);
}

static HANDLE
Open(_In_ PCWSTR Path, _In_ DWORD Disposition)
{
    HANDLE File = CreateFileW(Path, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, Disposition, 0, NULL);

    ok(File != INVALID_HANDLE_VALUE, "not opened, error %lu\n", GetLastError());
    return File;
}

static DWORD
UnitsOf(_In_ DWORD Size)
{
    return (Size + UNIT - 1) / UNIT;
}

typedef enum { Nothing, Trim, Less, More, SameEnd, LargerEnd, SmallerEnd, NextWrite, FarWrite, WriteAll, Decompress, Truncate, Zero, LastStep } STEP;
static const char *const StepNames[] =
{
    "nothing", "trim", "less", "more", "same end", "larger end", "smaller end", "next write", "far write", "all written", "decompress",
    "truncate", "zero"
};

static VOID
TestStep(_In_ PCWSTR Path, _In_ DWORD Cluster, _In_ DWORD Size, _In_ STEP Step)
{
    HANDLE File, Other, Third;
    DWORD Units = UnitsOf(Size), NewSize = Size, Second = 0, SecondLength = 0, Written = Size, NewUnits, i;
    LONGLONG Behind = RESERVED - Units * UNIT, Before, Stored;

    File = Open(Path, CREATE_ALWAYS);
    if (File == INVALID_HANDLE_VALUE)
        return;
    Other = Open(Path, OPEN_EXISTING);
    ok(SetFormat(File, COMPRESSION_FORMAT_LZNT1), "not compressed, error %lu\n", GetLastError());
    ok(!Size || Write(File, 0, Size), "not written, error %lu\n", GetLastError());
    ok(FlushFileBuffers(File), "not flushed, error %lu\n", GetLastError());
    /* data that was in the file record moves to one cluster */
    Stored = max(Allocated(File), Size ? Cluster : 0);
    ok(SetAllocation(File, RESERVED), "not reserved, error %lu\n", GetLastError());
    ok(Allocated(File) == Stored + Behind, "allocation %#I64x, not %#I64x and %#I64x\n", Allocated(File), Stored, Behind);
    CheckAllocated(File, Other, Cluster, Behind, Units);
    CheckData(File, Size, Size, 0, 0);
    Before = Allocated(File);

    switch (Step)
    {
        case Nothing:
            break;
        case Trim:
            ok(SetAllocation(File, Size), "error %lu\n", GetLastError());
            Behind = 0;
            break;
        case Less:
            ok(SetAllocation(File, RESERVED - UNIT - 1), "error %lu\n", GetLastError());
            Behind -= UNIT;
            ok(Allocated(File) == Before - UNIT, "allocation %#I64x after %#I64x\n", Allocated(File), Before);
            break;
        case More:
            ok(SetAllocation(File, RESERVED + 1), "error %lu\n", GetLastError());
            Behind += Cluster;
            ok(Allocated(File) == Before + Cluster, "allocation %#I64x after %#I64x\n", Allocated(File), Before);
            break;
        case SameEnd:
            ok(SetEnd(File, Size), "error %lu\n", GetLastError());
            Behind = 0;
            break;
        case LargerEnd:
            NewSize = 0x51234;
            ok(SetEnd(File, NewSize), "error %lu\n", GetLastError());
            Behind = 0;
            break;
        case SmallerEnd:
            NewSize = Written = Size / 2;
            ok(SetEnd(File, NewSize), "error %lu\n", GetLastError());
            ok(FlushFileBuffers(File), "not flushed, error %lu\n", GetLastError());
            Behind = 0;
            break;
        case NextWrite:
            Second = Size;
            SecondLength = 0x3000;
            break;
        case FarWrite:
            Second = 0x52000;
            SecondLength = 0x3000;
            break;
        case WriteAll:
            for (i = Size; i < RESERVED; i += 0x3000)
                ok(Write(File, i, min(0x3000, RESERVED - i)), "%#lx: error %lu\n", i, GetLastError());
            ok(FlushFileBuffers(File), "not flushed, error %lu\n", GetLastError());
            NewSize = Written = RESERVED;
            Behind = 0;
            break;
        case Decompress:
            ok(SetFormat(File, COMPRESSION_FORMAT_NONE), "error %lu\n", GetLastError());
            Behind = 0;
            break;
        case Truncate:
            Third = Open(Path, TRUNCATE_EXISTING);
            CloseHandle(Third);
            NewSize = Written = 0;
            Behind = 0;
            break;
        case Zero:
            ok(SetAllocation(File, 0), "error %lu\n", GetLastError());
            NewSize = Written = 0;
            Behind = 0;
            break;
        default:
            break;
    }
    if (SecondLength)
    {
        ok(Write(File, Second, SecondLength), "error %lu\n", GetLastError());
        ok(FlushFileBuffers(File), "not flushed, error %lu\n", GetLastError());
        NewSize = Second + SecondLength;
        Behind = RESERVED - UnitsOf(NewSize) * UNIT;
    }
    NewUnits = UnitsOf(NewSize);
    CheckAllocated(File, Other, Cluster, Behind, NewUnits);
    CheckData(File, NewSize, min(Written, NewSize), Second, SecondLength);
    CheckData(Other, NewSize, min(Written, NewSize), Second, SecondLength);

    /* the reservation lasts as long as any handle */
    Before = Allocated(File);
    CloseHandle(File);
    ok(Allocated(Other) == Before, "allocation %#I64x after the first handle was closed, not %#I64x\n", Allocated(Other), Before);
    CloseHandle(Other);
    File = Open(Path, OPEN_EXISTING);
    ok(Allocated(File) <= NewUnits * UNIT, "allocation %#I64x after the last handle was closed\n", Allocated(File));
    ok(Mapped(File, Cluster) == Allocated(File), "%#I64x bytes on the disk, allocation %#I64x\n", Mapped(File, Cluster), Allocated(File));
    CheckData(File, NewSize, min(Written, NewSize), Second, SecondLength);
    CloseHandle(File);
}

/* the last unit gets as many clusters as were asked for, and a unit that is there already gets no more */
static VOID
TestEmpty(_In_ PCWSTR Path, _In_ DWORD Cluster)
{
    static const struct { DWORD Asked, Clusters; } Steps[] =
    {
        { 1, 0x1 }, { UNIT, 0x1 }, { 0, 0 }, { UNIT, 0x10 }, { 0, 0 }, { 0x9000, 0x9 }, { 0x13000, 0xC }, { 0x1F000, 0xC }, { 0, 0 },
        { UNIT + 1, 0x11 }, { RESERVED + 1, 0x72 }, { RESERVED, 0x71 }, { 0, 0 }, { 0x8F001, 0x90 }, { 0, 0 }, { RESERVED, 0x80 }, { 0, 0 }
    };
    HANDLE File = Open(Path, CREATE_ALWAYS);
    LONGLONG Wanted;
    DWORD Asked, i;

    if (File == INVALID_HANDLE_VALUE)
        return;
    ok(SetFormat(File, COMPRESSION_FORMAT_LZNT1), "not compressed, error %lu\n", GetLastError());
    for (i = 0; i < _countof(Steps); i++)
    {
        Asked = Steps[i].Asked;
        Wanted = Steps[i].Clusters * Cluster;
        ok(SetAllocation(File, Asked), "%#lx: error %lu\n", Asked, GetLastError());
        ok(Allocated(File) == Wanted, "%#lx: allocation %#I64x, not %#I64x\n", Asked, Allocated(File), Wanted);
        ok(Mapped(File, Cluster) == Wanted, "%#lx: %#I64x bytes on the disk\n", Asked, Mapped(File, Cluster));
        CheckData(File, 0, 0, 0, 0);
    }
    CloseHandle(File);
}

/* a plain file keeps what it has reserved when it is compressed */
static VOID
TestCompressReserved(_In_ PCWSTR Path, _In_ DWORD Cluster, _In_ DWORD Size)
{
    HANDLE File = Open(Path, CREATE_ALWAYS), Other;

    if (File == INVALID_HANDLE_VALUE)
        return;
    Other = Open(Path, OPEN_EXISTING);
    ok(SetFormat(File, COMPRESSION_FORMAT_NONE), "not plain, error %lu\n", GetLastError());
    ok(Write(File, 0, Size), "not written, error %lu\n", GetLastError());
    ok(FlushFileBuffers(File), "not flushed, error %lu\n", GetLastError());
    ok(SetAllocation(File, RESERVED - 0x5000), "not reserved, error %lu\n", GetLastError());
    ok(SetFormat(File, COMPRESSION_FORMAT_LZNT1), "not compressed, error %lu\n", GetLastError());
    CheckAllocated(File, Other, Cluster, RESERVED - UnitsOf(Size) * UNIT, UnitsOf(Size));
    CheckData(File, Size, Size, 0, 0);
    CloseHandle(Other);
    CloseHandle(File);
}

static VOID
TestMapped(_In_ PCWSTR Path, _In_ DWORD Cluster)
{
    HANDLE File = Open(Path, CREATE_ALWAYS), Other, Section;
    PBYTE View;

    if (File == INVALID_HANDLE_VALUE)
        return;
    Other = Open(Path, OPEN_EXISTING);
    ok(SetFormat(File, COMPRESSION_FORMAT_LZNT1), "not compressed, error %lu\n", GetLastError());
    ok(Write(File, 0, 0x28000), "not written, error %lu\n", GetLastError());
    ok(FlushFileBuffers(File), "not flushed, error %lu\n", GetLastError());
    ok(SetAllocation(File, RESERVED), "not reserved, error %lu\n", GetLastError());
    Section = CreateFileMappingW(File, NULL, PAGE_READWRITE, 0, 0, NULL);
    ok(Section != NULL, "no section, error %lu\n", GetLastError());
    View = Section ? MapViewOfFile(Section, FILE_MAP_WRITE, 0, 0, 0) : NULL;
    ok(View != NULL, "no view, error %lu\n", GetLastError());
    if (View)
    {
        memset(View, 0, 0x28000);
        memcpy(View, Data, 0x12345);
        ok(FlushViewOfFile(View, 0) && FlushFileBuffers(File), "not flushed, error %lu\n", GetLastError());
        CheckAllocated(File, Other, Cluster, RESERVED - 3 * UNIT, 3);
        SetLastError(NO_ERROR);
        ok(!SetAllocation(File, 0x10000) && GetLastError() == ERROR_USER_MAPPED_FILE, "less than the view: error %lu\n", GetLastError());
        UnmapViewOfFile(View);
    }
    if (Section)
        CloseHandle(Section);
    CheckData(File, 0x28000, 0x12345, 0, 0);
    CloseHandle(Other);
    CloseHandle(File);
}

START_TEST(CompressedAllocation)
{
    static const DWORD Sizes[] = { 0, 0x200, 0x5000, 0x10000, 0x28000 };
    WCHAR Directory[MAX_PATH], Path[MAX_PATH], Stream[MAX_PATH + 8];
    DWORD Sectors = 1, Sector = 512, Unused, Seed, Random, Cluster, i;
    HANDLE File;
    STEP Step;
    BOOL Compressed;

    if (!GetTempPathW(_countof(Directory), Directory) || !GetTempFileNameW(Directory, L"rsv", 0, Path))
    {
        skip("no temporary file: %lu\n", GetLastError());
        return;
    }
    ok(GetVolumePathNameW(Path, Directory, _countof(Directory)) && GetDiskFreeSpaceW(Directory, &Sectors, &Sector, &Unused, &Unused),
       "no cluster size: %lu\n", GetLastError());
    Cluster = Sectors * Sector;
    File = Open(Path, OPEN_EXISTING);
    Compressed = SetFormat(File, COMPRESSION_FORMAT_LZNT1);
    CloseHandle(File);
    if (!Compressed || Cluster != 0x1000)
    {
        skip("no compressed files with clusters of 4096 bytes here\n");
        DeleteFileW(Path);
        return;
    }
    lstrcpyW(Stream, Path);
    lstrcatW(Stream, L":more");
    for (Random = 0; Random < 2; Random++)
    {
        for (i = 0, Seed = 7; i < sizeof(Data); i++)
        {
            Seed = Seed * 1103515245 + 12345;
            Data[i] = Random ? (BYTE)(Seed >> 16) : (BYTE)(i / 512 + 1);
        }
        for (i = 0; i < _countof(Sizes); i++)
        {
            for (Step = Nothing; Step < LastStep; Step++)
            {
                winetest_push_context("%s, %#lx bytes, %s", Random ? "random" : "repeated", Sizes[i], StepNames[Step]);
                TestStep(Path, Cluster, Sizes[i], Step);
                winetest_pop_context();
            }
            if (Sizes[i])
            {
                winetest_push_context("%s, %#lx bytes, compressed later", Random ? "random" : "repeated", Sizes[i]);
                TestCompressReserved(Path, Cluster, Sizes[i]);
                winetest_pop_context();
            }
        }
        winetest_push_context("%s, mapped", Random ? "random" : "repeated");
        TestMapped(Path, Cluster);
        winetest_pop_context();
        for (Step = Nothing; Step < LastStep; Step++)
        {
            winetest_push_context("%s, stream, %s", Random ? "random" : "repeated", StepNames[Step]);
            TestStep(Stream, Cluster, 0x15000, Step);
            winetest_pop_context();
        }
    }
    winetest_push_context("empty");
    TestEmpty(Path, Cluster);
    winetest_pop_context();
    DeleteFileW(Path);
}
