/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the headers and relocations of broken images
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <pseh/pseh2.h>

static DECLSPEC_ALIGN(16) UCHAR Image[0x1000];

typedef struct
{
    ULONG Flags;
    ULONG Offset;
    ULONG64 Size;
    NTSTATUS Status;
} HEADER_CASE;

static
void
MakeImage(
    _In_ ULONG Offset,
    _In_ USHORT Magic)
{
    PIMAGE_NT_HEADERS64 Headers = (PIMAGE_NT_HEADERS64)(Image + Offset);

    RtlZeroMemory(Image, sizeof(Image));
    ((PIMAGE_DOS_HEADER)Image)->e_magic = IMAGE_DOS_SIGNATURE;
    ((PIMAGE_DOS_HEADER)Image)->e_lfanew = Offset;
    Headers->Signature = IMAGE_NT_SIGNATURE;
    Headers->FileHeader.SizeOfOptionalHeader = sizeof(Headers->OptionalHeader);
    Headers->OptionalHeader.Magic = Magic;
    Headers->OptionalHeader.NumberOfRvaAndSizes = IMAGE_NUMBEROF_DIRECTORY_ENTRIES;
    Headers->OptionalHeader.DataDirectory[1].VirtualAddress = 0x800;
    Headers->OptionalHeader.DataDirectory[1].Size = 0x20;
}

static
NTSTATUS
QueryHeaders(
    _In_ ULONG Flags,
    _In_ PVOID Base,
    _In_ ULONG64 Size,
    _Out_ PIMAGE_NT_HEADERS *Headers)
{
    NTSTATUS Status;

    _SEH2_TRY
    {
        Status = RtlImageNtHeaderEx(Flags, Base, Size, Headers);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = STATUS_UNHANDLED_EXCEPTION;
    }
    _SEH2_END;
    return Status;
}

static
void
TestHeaders(void)
{
    static const HEADER_CASE Cases[] =
    {
        { 0, 0x80, 0, STATUS_INVALID_IMAGE_FORMAT },
        { 0, 0x80, 0x98, STATUS_INVALID_IMAGE_FORMAT },
        { 0, 0x80, 0x99, STATUS_SUCCESS },
        { 1, 0x80, 0, STATUS_SUCCESS },
        { 2, 0x80, 0x98, STATUS_INVALID_IMAGE_FORMAT },
        { 2, 0x80, 0x99, STATUS_SUCCESS },
        { 3, 0x80, 0, STATUS_SUCCESS },
        { 4, 0x80, 0x1000, STATUS_INVALID_PARAMETER },
        { 5, 0x80, 0x1000, STATUS_INVALID_PARAMETER },
    };
    PIMAGE_NT_HEADERS Headers;
    PUCHAR Hole;
    ULONG Index;

    for (Index = 0; Index < _countof(Cases); Index++)
    {
        MakeImage(Cases[Index].Offset, IMAGE_NT_OPTIONAL_HDR64_MAGIC);
        Headers = (PVOID)1;
        ok_hex(QueryHeaders(Cases[Index].Flags, Image, Cases[Index].Size, &Headers), Cases[Index].Status);
        ok_ptr(Headers, NT_SUCCESS(Cases[Index].Status) ? Image + Cases[Index].Offset : NULL);
    }

    Hole = VirtualAlloc(NULL, 0x10000, MEM_RESERVE, PAGE_NOACCESS);
    VirtualAlloc(Hole, PAGE_SIZE, MEM_COMMIT, PAGE_READWRITE);
    ((PIMAGE_DOS_HEADER)Hole)->e_magic = IMAGE_DOS_SIGNATURE;
    ((PIMAGE_DOS_HEADER)Hole)->e_lfanew = 0x5000;
    for (Index = 0; Index < 4; Index++)
    {
        NTSTATUS Expected = (Index & 2) ? STATUS_UNHANDLED_EXCEPTION : STATUS_INVALID_IMAGE_FORMAT;

        Headers = (PVOID)1;
        ok_hex(QueryHeaders(Index, Hole, 0x10000, &Headers), Expected);
        ok_ptr(Headers, NULL);
        Headers = (PVOID)1;
        ok_hex(QueryHeaders(Index, Hole + 0x5000, 0x10000, &Headers), Expected);
        ok_ptr(Headers, NULL);
    }
    ok_ptr(RtlImageNtHeader(Hole), NULL);
    VirtualFree(Hole, 0, MEM_RELEASE);
}

static
void
TestDirectory(void)
{
    ULONG Size;

    MakeImage(0x80, IMAGE_NT_OPTIONAL_HDR64_MAGIC);
    Size = 0x77;
    ok_ptr(RtlImageDirectoryEntryToData(Image, TRUE, 1, &Size), Image + 0x800);
    ok_hex(Size, 0x20);
    Size = 0x77;
    ok_ptr(RtlImageDirectoryEntryToData(Image + 2, FALSE, 1, &Size), NULL);
    ok_hex(Size, 0x20);

    /* Only the two known magic numbers name a header with directories */
    MakeImage(0x80, 0);
    ((PIMAGE_NT_HEADERS)(Image + 0x80))->FileHeader.SizeOfOptionalHeader = 0x4D;
    Size = 0x77;
    ok_ptr(RtlImageDirectoryEntryToData(Image, TRUE, 1, &Size), NULL);
    ok_hex(Size, 0x77);
    MakeImage(0x80, IMAGE_ROM_OPTIONAL_HDR_MAGIC);
    ((PIMAGE_NT_HEADERS)(Image + 0x80))->FileHeader.SizeOfOptionalHeader = 0x4B;
    Size = 0x77;
    ok_ptr(RtlImageDirectoryEntryToData(Image, TRUE, 1, &Size), NULL);
    ok_hex(Size, 0x77);
}

#ifdef _WIN64
static
void
TestRelocation(void)
{
    static const struct
    {
        USHORT Entries[3];
        ULONG Count;
        ULONG Used;
        ULONG64 Result;
    } Cases[] =
    {
        { { 0x0000 }, 1, 1, 0x1111222233334444 },
        { { 0x1000 }, 1, 1, 0x1111222233334449 },
        { { 0x2000 }, 1, 1, 0x111122223333C444 },
        { { 0x3000 }, 1, 1, 0x111122223338C444 },
        { { 0x4000, 0x8000 }, 2, 2, 0x111122223333444A },
        { { 0x4000, 0x8000, 0xA000 }, 1, 2, 0x111122223333444A },
        { { 0xA000 }, 1, 1, 0x111122253338C444 },
        { { 0x5000 }, 1, 0, 0x1111222233334444 },
        { { 0x6000 }, 1, 0, 0x1111222233334444 },
        { { 0x7000 }, 1, 0, 0x1111222233334444 },
        { { 0x8000 }, 1, 0, 0x1111222233334444 },
        { { 0x9000 }, 1, 0, 0x1111222233334444 },
        { { 0xB000 }, 1, 0, 0x1111222233334444 },
        { { 0x1000, 0x5000 }, 2, 0, 0x1111222233334449 },
    };
    PVOID (NTAPI *pLdrProcessRelocationBlock)(ULONG_PTR, ULONG, PUSHORT, LONG_PTR);
    ULONG64 Data;
    PVOID Next;
    ULONG Index;

    pLdrProcessRelocationBlock = (PVOID)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "LdrProcessRelocationBlock");
    for (Index = 0; Index < _countof(Cases); Index++)
    {
        Data = 0x1111222233334444;
        Next = pLdrProcessRelocationBlock((ULONG_PTR)&Data, Cases[Index].Count, (PUSHORT)Cases[Index].Entries, 0x300058000);
        ok(Next == (Cases[Index].Used ? &Cases[Index].Entries[Cases[Index].Used] : NULL), "%lu: next is %p\n", Index, Next);
        ok(Data == Cases[Index].Result, "%lu: data is %I64x, expected %I64x\n", Index, Data, Cases[Index].Result);
    }
}
#endif

START_TEST(RtlImageHeaders)
{
    TestHeaders();
    TestDirectory();
#ifdef _WIN64
    TestRelocation();
#endif
}
