/*
 * PROJECT:     LiberNT boot loader host tests
 * LICENSE:     GPL-3.0 (https://spdx.org/licenses/GPL-3.0)
 * PURPOSE:     Check loader NLS page contents and failure cleanup before user mapping
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "bootloader/winload/registry.c"
#include <hostcheck.h>

enum { ControlKey = 1, NlsKey, CodePageKey, LanguageKey };

static UCHAR Pages[MM_PAGE_SIZE * 4], Files[OSL_NLS_FILES][MM_PAGE_SIZE + 1];
static ULONG Sizes[OSL_NLS_FILES], Reads, Frees, Allocations;
static SIZE_T Requested;
static BOOLEAN Shared, FailAllocation;

ULONG RgFindKey(PRG_HIVE Hive, ULONG Key, PCWSTR Name)
{
    if (!wcscmp(Name, L"Control") && Key == OslControlSet)
        return ControlKey;
    if (!wcscmp(Name, L"NLS") && Key == ControlKey)
        return NlsKey;
    HOST_CHECK(Key == NlsKey);
    return !wcscmp(Name, L"CodePage") ? CodePageKey : LanguageKey;
}

/* A selector names a value, and that value the file: 0 for ANSI, 1 for OEM, 2 for the case table */
BOOLEAN RgFindValue(PRG_HIVE Hive, ULONG Key, PCWSTR Name, PRG_VALUE Found)
{
    PCWSTR Value = Name;

    if (!wcscmp(Name, L"ACP"))
        Value = L"0";
    else if (!wcscmp(Name, L"OEMCP"))
        Value = Shared ? L"0" : L"1";
    else if (!wcscmp(Name, L"Default"))
        Value = L"2";
    HOST_CHECK(Key == (Value[0] == L'2' ? LanguageKey : CodePageKey));
    Found->Data = (PUCHAR)Value;
    Found->Length = 2 * sizeof(WCHAR);
    Found->Type = REG_SZ;
    return TRUE;
}

PVOID FsReadFileA(PDK_DEVICE Device, PCSTR Path, PULONG Size)
{
    static const CHAR Prefix[] = "root\\system32\\";
    ULONG Index = Path[sizeof(Prefix) - 1] - '0';

    HOST_CHECK(!Device && !strncmp(Path, Prefix, sizeof(Prefix) - 1) && Index < OSL_NLS_FILES);
    HOST_CHECK(!(Reads & (1u << Index)));
    Reads |= 1u << Index;
    *Size = Sizes[Index];
    return Files[Index];
}

VOID FwFreePages(PVOID Memory, SIZE_T Size)
{
    ULONG Index = (ULONG)(((PUCHAR)Memory - Files[0]) / sizeof(Files[0]));

    HOST_CHECK(Index < OSL_NLS_FILES && Memory == Files[Index] && Size == Sizes[Index] && !(Frees & (1u << Index)));
    Frees |= 1u << Index;
}

PVOID MmAllocateMemoryWithType(SIZE_T Size, TYPE_OF_MEMORY Type)
{
    HOST_CHECK(Type == LoaderNlsData);
    ++Allocations;
    Requested = Size;
    return FailAllocation ? NULL : Pages;
}

VOID FwPrint(PCWSTR Format, ...) { }
PVOID PaToVa(PVOID Pa) { return (PUCHAR)Pa + 0x100000000ULL; }

static VOID TestTables(BOOLEAN SameCodePage)
{
    NLS_DATA_BLOCK Tables = {0};
    LOADER_PARAMETER_BLOCK Block = { .NlsData = &Tables };
    ULONG CasePage = SameCodePage ? 1 : 2;
    ULONG Bytes = (CasePage + 2) * MM_PAGE_SIZE;
    ULONG Index, Offset;

    Shared = SameCodePage;
    Sizes[0] = 1;
    Sizes[1] = MM_PAGE_SIZE;
    Sizes[2] = MM_PAGE_SIZE + 1;
    Reads = Frees = Allocations = 0;
    memset(Pages, 0xa5, sizeof(Pages));
    for (Index = 0; Index < OSL_NLS_FILES; ++Index)
        memset(Files[Index], 0x55 + Index, sizeof(Files[Index]));
    HOST_CHECK(OslLoadNlsData(&Block, NULL, "root\\"));
    HOST_CHECK(Reads == (Shared ? 5 : 7) && Frees == Reads && Allocations == 1 && Requested == Bytes);
    HOST_CHECK(Tables.AnsiCodePageData == PaToVa(Pages));
    HOST_CHECK(Tables.OemCodePageData == PaToVa(Pages + (Shared ? 0 : MM_PAGE_SIZE)));
    HOST_CHECK(Tables.UnicodeCodePageData == PaToVa(Pages + CasePage * MM_PAGE_SIZE));
    for (Offset = 0; Offset < sizeof(Pages); ++Offset)
    {
        ULONG Start;

        Index = Offset < MM_PAGE_SIZE ? 0 : (Offset < CasePage * MM_PAGE_SIZE ? 1 : 2);
        Start = Index == 2 ? CasePage * MM_PAGE_SIZE : Index * MM_PAGE_SIZE;
        HOST_CHECK(Pages[Offset] == (Offset >= Bytes ? 0xa5 : (Offset - Start < Sizes[Index] ? 0x55 + Index : 0)));
    }
}

static VOID TestFailure(ULONG First, ULONG Second, ULONG ExpectedReads, ULONG ExpectedAllocations)
{
    NLS_DATA_BLOCK Tables = {0};
    LOADER_PARAMETER_BLOCK Block = { .NlsData = &Tables };

    Shared = FALSE;
    FailAllocation = TRUE;
    Sizes[0] = First;
    Sizes[1] = Second;
    Sizes[2] = 1;
    Reads = Frees = Allocations = 0;
    HOST_CHECK(!OslLoadNlsData(&Block, NULL, "root\\"));
    HOST_CHECK(Reads == ExpectedReads && Frees == Reads && Allocations == ExpectedAllocations);
    HOST_CHECK(!Tables.AnsiCodePageData && !Tables.OemCodePageData && !Tables.UnicodeCodePageData);
}

int main(int argc, char **argv)
{
    if (argc == 1 || !strcmp(argv[1], "pages"))
    {
        TestTables(FALSE);
        TestTables(TRUE);
    }
    if (argc == 1 || !strcmp(argv[1], "sizes"))
    {
        TestFailure(1, 1, 7, 1);
        TestFailure(MAXULONG, 1, 1, 0);
        TestFailure(MAXULONG - MM_PAGE_SIZE + 1, 1, 3, 0);
        TestFailure(0, 1, 1, 0);
    }
    return HOST_CHECK_DONE();
}
