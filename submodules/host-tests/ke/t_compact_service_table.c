/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A window manager's table of routine RVAs is compacted into offsets over stack argument counts
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/ke/procctrl.c"
#include <hostrt.h>

#define TABLE_RVA 0x96000
#define ENTRIES 7

/* The first services of the 26100 window manager: routine RVAs, stack argument bytes, and the compacted entries */
static const ULONG FileEntries[ENTRIES] = { 0x1cc0, 0x1010, 0x19d0, 0x2e60, 0x1760, 0x1670, 0x2110 };
static const UCHAR Arguments[ENTRIES] = { 0x00, 0x08, 0x00, 0x00, 0x00, 0x0c, 0x1c };
static const ULONG Compacted[ENTRIES] = { 0xff6bcc00, 0xff6b0102, 0xff6b9d00, 0xff6ce600, 0xff6b7600, 0xff6b6703, 0xff6c1107 };

static UCHAR Image[TABLE_RVA + 0x1000];

static PULONG FillTable(VOID)
{
    PULONG Table = (PULONG)&Image[TABLE_RVA];

    RtlCopyMemory(Table, FileEntries, sizeof(FileEntries));
    return Table;
}

int main(void)
{
    PULONG Table = FillTable();
    ULONG i;

    HOST_CHECK(KiIsCompactServiceTable(Table) == FALSE);

    KeCompactServiceTable(Image, Table, ENTRIES, Arguments);
    for (i = 0; i < ENTRIES; i++)
        HOST_CHECK_MSG(Table[i] == Compacted[i], "entry %u is %#x instead of %#x", (unsigned)i, (unsigned)Table[i], (unsigned)Compacted[i]);
    HOST_CHECK(KiIsCompactServiceTable(Table) == TRUE);
    HOST_CHECK(KiIsCompactServiceTable(FileEntries) == FALSE);
    HOST_CHECK(KiIsCompactServiceTable(NULL) == FALSE);

    /* Another session maps its own copy of the image at the same address */
    Table = FillTable();
    KeCompactServiceTable(Image, Table, ENTRIES, Arguments);
    for (i = 0; i < ENTRIES; i++)
        HOST_CHECK_MSG(Table[i] == Compacted[i], "entry %u is %#x instead of %#x", (unsigned)i, (unsigned)Table[i], (unsigned)Compacted[i]);

    HOST_CHECK(KiIsCompactServiceTable(&Image[TABLE_RVA + 0x100]) == FALSE);
    KeCompactServiceTable(Image, (PULONG)&Image[TABLE_RVA + 0x100], 0, Arguments);
    KeCompactServiceTable(Image, (PULONG)&Image[TABLE_RVA + 0x200], 0, Arguments);
    KeCompactServiceTable(Image, (PULONG)&Image[TABLE_RVA + 0x300], 0, Arguments);
    HOST_CHECK(KiIsCompactServiceTable(Table) == TRUE);
    HOST_CHECK(KiIsCompactServiceTable(&Image[TABLE_RVA + 0x100]) == TRUE);
    HOST_CHECK(KiIsCompactServiceTable(&Image[TABLE_RVA + 0x300]) == TRUE);
    return HOST_CHECK_DONE();
}
