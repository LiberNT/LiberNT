/*
 * PROJECT:     LiberNT boot loader host tests
 * LICENSE:     GPL-3.0 (https://spdx.org/licenses/GPL-3.0)
 * PURPOSE:     Check loader NLS page contents and failure cleanup before user mapping
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#define _In_
#define _Inout_
#define TRUE 1
#define FALSE 0
#define MAXULONG UINT32_MAX
#define MM_PAGE_SIZE 4096u
#define OSL_PATH_CHARS 260
#define ALIGN_UP_BY(n, a) (((n) + (a) - 1) & ~((a) - 1))
#define RtlCopyMemory memcpy
#define RtlZeroMemory(p, n) memset(p, 0, n)
#define _stricmp strcasecmp
#define FwPrint(...) ((void)0)
#define PaToVa(p) (p)
#define CHECK(expr) do { if (!(expr)) { fprintf(stderr, "Failed at %d: %s\n", __LINE__, #expr); exit(1); } } while (0)

typedef int BOOLEAN;
typedef char CHAR;
typedef const char *PCSTR;
typedef uint32_t ULONG;
typedef unsigned char *PUCHAR;
typedef void *PVOID, *PDK_DEVICE;
typedef struct { PVOID AnsiCodePageData, OemCodePageData, UnicodeCodePageData; } NLS_DATA_BLOCK, *PNLS_DATA_BLOCK;
typedef struct { PNLS_DATA_BLOCK NlsData; } LOADER_PARAMETER_BLOCK, *PLOADER_PARAMETER_BLOCK;
enum { LoaderNlsData };

static unsigned char Pages[MM_PAGE_SIZE * 4], Files[3][MM_PAGE_SIZE + 1];
static ULONG Sizes[3], Reads, Frees, Allocations, Requested;
static BOOLEAN Shared, FailAllocation;

static BOOLEAN
OslQueryNlsFile(const wchar_t *Group, const wchar_t *Selector, CHAR *Name, size_t Size)
{
    CHECK(Size >= 2);
    Name[0] = Group[0] == L'L' ? '2' : (Shared || Selector[0] == L'A' ? '0' : '1');
    Name[1] = 0;
    return TRUE;
}

static int
RtlStringCbPrintfA(CHAR *Output, size_t Size, PCSTR Format, PCSTR Root, PCSTR File)
{
    int Length = snprintf(Output, Size, Format, Root, File);
    return Length >= 0 && (size_t)Length < Size ? 0 : -1;
}

static PVOID
FsReadFileA(PDK_DEVICE Device, PCSTR Path, ULONG *Size)
{
    ULONG Index = Path[0] - '0';

    CHECK(!Device && Index < 3 && !Path[1]);
    CHECK(!(Reads & (1u << Index)));
    Reads |= 1u << Index;
    *Size = Sizes[Index];
    return Files[Index];
}

static void
FwFreePages(PVOID Address, size_t Size)
{
    for (ULONG Index = 0; Index < 3; ++Index)
    {
        if (Address == Files[Index])
        {
            CHECK(Size == Sizes[Index] && !(Frees & (1u << Index)));
            Frees |= 1u << Index;
            return;
        }
    }
    CHECK(FALSE);
}

static PUCHAR
MmAllocateMemoryWithType(size_t Size, int Type)
{
    CHECK(Type == LoaderNlsData);
    ++Allocations;
    Requested = Size;
    return FailAllocation ? NULL : Pages;
}

#include "nls.inc"

static void
TestTables(BOOLEAN SameCodePage)
{
    NLS_DATA_BLOCK Tables = {0};
    LOADER_PARAMETER_BLOCK Block = {&Tables};
    ULONG CasePage = SameCodePage ? 1 : 2;
    ULONG Bytes = (CasePage + 2) * MM_PAGE_SIZE;

    Shared = SameCodePage;
    Sizes[0] = 1;
    Sizes[1] = MM_PAGE_SIZE;
    Sizes[2] = MM_PAGE_SIZE + 1;
    Reads = Frees = Allocations = 0;
    memset(Pages, 0xa5, sizeof(Pages));
    for (ULONG Index = 0; Index < 3; ++Index)
        memset(Files[Index], 0x55 + Index, sizeof(Files[Index]));
    CHECK(OslLoadNlsData(&Block, NULL, ""));
    CHECK(Reads == (Shared ? 5 : 7) && Frees == Reads && Allocations == 1 && Requested == Bytes);
    CHECK(Tables.AnsiCodePageData == Pages);
    CHECK(Tables.OemCodePageData == Pages + (Shared ? 0 : MM_PAGE_SIZE));
    CHECK(Tables.UnicodeCodePageData == Pages + CasePage * MM_PAGE_SIZE);
    for (ULONG Offset = 0; Offset < sizeof(Pages); ++Offset)
    {
        ULONG Index = Offset < MM_PAGE_SIZE ? 0 : (Offset < CasePage * MM_PAGE_SIZE ? 1 : 2);
        ULONG Start = Index == 2 ? CasePage * MM_PAGE_SIZE : Index * MM_PAGE_SIZE;
        CHECK(Pages[Offset] == (Offset >= Bytes ? 0xa5 : (Offset - Start < Sizes[Index] ? 0x55 + Index : 0)));
    }
}

static void
TestFailure(ULONG First, ULONG Second, ULONG ExpectedReads, ULONG ExpectedAllocations)
{
    NLS_DATA_BLOCK Tables = {0};
    LOADER_PARAMETER_BLOCK Block = {&Tables};

    Shared = FALSE;
    FailAllocation = TRUE;
    Sizes[0] = First;
    Sizes[1] = Second;
    Sizes[2] = 1;
    Reads = Frees = Allocations = 0;
    CHECK(!OslLoadNlsData(&Block, NULL, ""));
    CHECK(Reads == ExpectedReads && Frees == Reads && Allocations == ExpectedAllocations);
    CHECK(!Tables.AnsiCodePageData && !Tables.OemCodePageData && !Tables.UnicodeCodePageData);
}

int
main(int argc, char **argv)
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
    return 0;
}
