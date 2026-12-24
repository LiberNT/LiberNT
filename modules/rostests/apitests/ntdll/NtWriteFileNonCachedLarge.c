/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test one uncached write that is larger than the free system address space of i386
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define WRITE_BYTES (456UL * 1024 * 1024)
#define TRIM_BYTES 1000
#define CHECK_STRIDE (4UL * 1024 * 1024)
#define VIEW_OFFSET (440UL * 1024 * 1024)
#define VIEW_BYTES 0x10000
#define PIECE_BYTES (16UL * 1024 * 1024)
#define SECTOR_BYTES 512
#define SMALL_BYTES (2 * PIECE_BYTES + 8 * PAGE_SIZE)

static ULONG
PageStamp(
    _In_ ULONG Offset,
    _In_ ULONG Seed)
{
    return (Offset / PAGE_SIZE) * 0x9E3779B1UL + Seed;
}

static VOID
FillBuffer(
    _Out_writes_bytes_(WRITE_BYTES) PUCHAR Buffer,
    _In_ ULONG Seed)
{
    ULONG Offset;

    for (Offset = 0; Offset < WRITE_BYTES; Offset += PAGE_SIZE)
    {
        *(PULONG)(Buffer + Offset) = PageStamp(Offset, Seed);
        *(PULONG)(Buffer + Offset + PAGE_SIZE - sizeof(ULONG)) = PageStamp(Offset, Seed);
    }
}

static BOOL
IsPageRight(
    _In_reads_bytes_(PAGE_SIZE) const UCHAR *Page,
    _In_ ULONG Offset,
    _In_ ULONG Seed)
{
    return *(const ULONG *)Page == PageStamp(Offset, Seed) &&
           *(const ULONG *)(Page + PAGE_SIZE - sizeof(ULONG)) == PageStamp(Offset, Seed);
}

static VOID
WriteAll(
    _In_ HANDLE File,
    _In_ PCSTR Case,
    _In_reads_bytes_(Length) const UCHAR *Buffer,
    _In_ ULONG Length)
{
    LARGE_INTEGER Position = { { 0 } }, Current = { { 0 } };
    DWORD Bytes = 0;

    ok(WriteFile(File, Buffer, Length, &Bytes, NULL), "%s: WriteFile failed, error %lu\n", Case, GetLastError());
    ok(Bytes == Length, "%s: %lu bytes written, not %lu\n", Case, Bytes, Length);
    ok(SetFilePointerEx(File, Position, &Current, FILE_CURRENT), "%s: error %lu\n", Case, GetLastError());
    ok(Current.QuadPart == Length, "%s: the file pointer is %I64d\n", Case, Current.QuadPart);
}

static VOID
CheckFile(
    _In_ PCWSTR FileName,
    _In_ PCSTR Case,
    _In_ ULONG Length,
    _In_ ULONG Seed)
{
    static DECLSPEC_ALIGN(16) UCHAR Page[PAGE_SIZE];
    ULONG Offset, Wrong = 0, First = 0;
    LARGE_INTEGER Position = { { 0 } }, Size = { { 0 } };
    DWORD Bytes;
    HANDLE File;

    File = CreateFileW(FileName, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "%s: CreateFileW failed, error %lu\n", Case, GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        return;
    ok(GetFileSizeEx(File, &Size), "%s: GetFileSizeEx failed, error %lu\n", Case, GetLastError());
    ok(Size.QuadPart == Length, "%s: the size is %I64d\n", Case, Size.QuadPart);
    for (Offset = 0; Offset + PAGE_SIZE <= Length; Offset += CHECK_STRIDE)
    {
        Position.QuadPart = Offset;
        Bytes = 0;
        if (!SetFilePointerEx(File, Position, NULL, FILE_BEGIN) || !ReadFile(File, Page, PAGE_SIZE, &Bytes, NULL) ||
            Bytes != PAGE_SIZE || !IsPageRight(Page, Offset, Seed))
        {
            if (Wrong++ == 0)
                First = Offset;
        }
    }
    ok(Wrong == 0, "%s: %lu pages are wrong, the first at 0x%lx\n", Case, Wrong, First);
    CloseHandle(File);
}

static VOID
TestNewFile(
    _In_ PCWSTR FileName,
    _In_ PUCHAR Buffer)
{
    FILE_END_OF_FILE_INFO EndOfFile;
    HANDLE File;

    FillBuffer(Buffer, 0x11111111);
    File = CreateFileW(FileName, GENERIC_WRITE, FILE_SHARE_DELETE, NULL, CREATE_ALWAYS,
                       FILE_FLAG_NO_BUFFERING | FILE_FLAG_WRITE_THROUGH, NULL);
    ok(File != INVALID_HANDLE_VALUE, "CreateFileW failed, error %lu\n", GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        return;
    WriteAll(File, "a new file", Buffer, WRITE_BYTES);
    EndOfFile.EndOfFile.QuadPart = WRITE_BYTES - TRIM_BYTES;
    ok(SetFileInformationByHandle(File, FileEndOfFileInfo, &EndOfFile, sizeof(EndOfFile)),
       "SetFileInformationByHandle failed, error %lu\n", GetLastError());
    CloseHandle(File);
    CheckFile(FileName, "a new file", WRITE_BYTES - TRIM_BYTES, 0x11111111);
}

static VOID
TestWriteThrough(
    _In_ PCWSTR FileName,
    _In_ PUCHAR Buffer,
    _In_ BOOL Mapped)
{
    PCSTR Case = Mapped ? "write-through with a view" : "write-through";
    ULONG Seed = Mapped ? 0x33333333 : 0x22222222;
    HANDLE File, Section = NULL;
    PUCHAR View = NULL;

    FillBuffer(Buffer, Seed);
    File = CreateFileW(FileName, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_DELETE, NULL,
                       Mapped ? OPEN_EXISTING : CREATE_ALWAYS, FILE_FLAG_WRITE_THROUGH, NULL);
    ok(File != INVALID_HANDLE_VALUE, "%s: CreateFileW failed, error %lu\n", Case, GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        return;
    if (Mapped)
    {
        Section = CreateFileMappingW(File, NULL, PAGE_READONLY, 0, 0, NULL);
        ok(Section != NULL, "%s: CreateFileMappingW failed, error %lu\n", Case, GetLastError());
        if (Section)
            View = MapViewOfFile(Section, FILE_MAP_READ, 0, VIEW_OFFSET, VIEW_BYTES);
        ok(View != NULL, "%s: MapViewOfFile failed, error %lu\n", Case, GetLastError());
        ok(View && IsPageRight(View, VIEW_OFFSET, 0x22222222), "%s: the view has other data before\n", Case);
    }
    WriteAll(File, Case, Buffer, WRITE_BYTES - TRIM_BYTES);
    if (Mapped)
    {
        ok(View && IsPageRight(View, VIEW_OFFSET, Seed), "%s: the view has old data\n", Case);
        if (View)
            UnmapViewOfFile(View);
        if (Section)
            CloseHandle(Section);
    }
    CloseHandle(File);
    CheckFile(FileName, Case, WRITE_BYTES - TRIM_BYTES, Seed);
}

static VOID
FillSmall(
    _Out_writes_bytes_(SMALL_BYTES) PUCHAR Buffer,
    _In_ ULONG Seed)
{
    ULONG i;

    for (i = 0; i < SMALL_BYTES / sizeof(ULONG); i++)
        ((PULONG)Buffer)[i] = i * 0x9E3779B1UL + Seed;
}

static ULONG
FirstDifference(
    _In_reads_bytes_(Length) const UCHAR *First,
    _In_reads_bytes_(Length) const UCHAR *Second,
    _In_ ULONG Length)
{
    return (ULONG)RtlCompareMemory(First, Second, Length);
}

static VOID
TestPieceBoundary(
    _In_ PCWSTR FileName,
    _In_ PUCHAR Buffer,
    _In_ BOOL Buffering,
    _In_ BOOL Mapped,
    _In_ ULONG Offset,
    _In_ ULONG Length)
{
    PUCHAR Expected = Buffer + SMALL_BYTES, Read = Buffer + 2 * SMALL_BYTES, View = NULL;
    HANDLE File, Section = NULL;
    LARGE_INTEGER Size = { { 0 } };
    OVERLAPPED Position = { 0 };
    DWORD Bytes = 0;
    ULONG Same;

    winetest_push_context("%s%s, %lu bytes at %lu", Buffering ? "write-through" : "no buffering", Mapped ? " with a view" : "",
                          Length, Offset);
    File = CreateFileW(FileName, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_DELETE, NULL, CREATE_ALWAYS,
                       FILE_FLAG_WRITE_THROUGH | (Buffering ? 0 : FILE_FLAG_NO_BUFFERING), NULL);
    ok(File != INVALID_HANDLE_VALUE, "CreateFileW failed, error %lu\n", GetLastError());
    if (File == INVALID_HANDLE_VALUE)
    {
        winetest_pop_context();
        return;
    }

    FillSmall(Expected, 0x44444444);
    ok(WriteFile(File, Expected, SMALL_BYTES, &Bytes, &Position) && Bytes == SMALL_BYTES, "%lu bytes, error %lu\n", Bytes,
       GetLastError());
    if (Mapped)
    {
        Section = CreateFileMappingW(File, NULL, PAGE_READONLY, 0, 0, NULL);
        ok(Section != NULL, "CreateFileMappingW failed, error %lu\n", GetLastError());
        if (Section)
            View = MapViewOfFile(Section, FILE_MAP_READ, 0, 0, SMALL_BYTES);
        ok(View != NULL, "MapViewOfFile failed, error %lu\n", GetLastError());
        if (View)
        {
            Same = FirstDifference(View, Expected, SMALL_BYTES);
            ok(Same == SMALL_BYTES, "the view is different at %lu before the write\n", Same);
        }
    }

    FillSmall(Buffer, 0x55555555);
    RtlCopyMemory(Expected + Offset, Buffer, Length);
    Position.Offset = Offset;
    ok(WriteFile(File, Buffer, Length, &Bytes, &Position), "WriteFile failed, error %lu\n", GetLastError());
    ok(Bytes == Length, "%lu bytes written\n", Bytes);
    ok(GetFileSizeEx(File, &Size) && Size.QuadPart == SMALL_BYTES, "the size is %I64d\n", Size.QuadPart);
    if (View)
    {
        Same = FirstDifference(View, Expected, SMALL_BYTES);
        ok(Same == SMALL_BYTES, "the view is different at %lu\n", Same);
        UnmapViewOfFile(View);
    }
    if (Section)
        CloseHandle(Section);
    Position.Offset = 0;
    ok(ReadFile(File, Read, SMALL_BYTES, &Bytes, &Position) && Bytes == SMALL_BYTES, "%lu bytes, error %lu\n", Bytes,
       GetLastError());
    Same = FirstDifference(Read, Expected, SMALL_BYTES);
    ok(Same == SMALL_BYTES, "the file is different at %lu\n", Same);
    CloseHandle(File);
    winetest_pop_context();
}

static VOID
TestPieceBoundaries(
    _In_ PCWSTR FileName,
    _In_ PUCHAR Buffer)
{
    static const ULONG Lengths[] =
    {
        PIECE_BYTES - SECTOR_BYTES, PIECE_BYTES, PIECE_BYTES + SECTOR_BYTES, 2 * PIECE_BYTES, 2 * PIECE_BYTES + SECTOR_BYTES
    };
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Lengths); i++)
    {
        TestPieceBoundary(FileName, Buffer, FALSE, FALSE, 0, Lengths[i]);
        TestPieceBoundary(FileName, Buffer, FALSE, FALSE, SECTOR_BYTES, Lengths[i]);
        TestPieceBoundary(FileName, Buffer, TRUE, FALSE, 0, Lengths[i] + 1);
        TestPieceBoundary(FileName, Buffer, TRUE, TRUE, 1, Lengths[i]);
        TestPieceBoundary(FileName, Buffer, TRUE, TRUE, PAGE_SIZE, Lengths[i] - 1);
    }
}

START_TEST(NtWriteFileNonCachedLarge)
{
    WCHAR TempPath[MAX_PATH], FileName[MAX_PATH];
    PUCHAR Buffer;

    Buffer = VirtualAlloc(NULL, WRITE_BYTES, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    ok(Buffer != NULL, "VirtualAlloc failed, error %lu\n", GetLastError());
    if (!Buffer)
        return;
    if (GetTempPathW(RTL_NUMBER_OF(TempPath), TempPath) && GetTempFileNameW(TempPath, L"ncl", 0, FileName))
    {
        TestNewFile(FileName, Buffer);
        TestWriteThrough(FileName, Buffer, FALSE);
        TestWriteThrough(FileName, Buffer, TRUE);
        TestPieceBoundaries(FileName, Buffer);
        ok(DeleteFileW(FileName), "DeleteFileW failed, error %lu\n", GetLastError());
    }
    else
    {
        ok(FALSE, "no temporary file, error %lu\n", GetLastError());
    }
    VirtualFree(Buffer, 0, MEM_RELEASE);
}
