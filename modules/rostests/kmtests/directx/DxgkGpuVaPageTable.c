/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     GPU page-table geometry derived from the miniport's declaration
 *
 * dxgkrnl does not choose the page-table shape; the miniport declares it and
 * dxgkrnl must index it exactly.  A shift computed one level off walks the
 * wrong table and maps the wrong physical page.
 */

#include <kmt_test.h>
#include "gpuva_core.h"

/* The common 4-level, 9-bits-per-level, 48-bit layout. */
static VOID InitFourLevel(_Out_ PDXGK_GPUVA_GEOMETRY Geometry)
{
    ULONG Level;

    RtlZeroMemory(Geometry, sizeof(*Geometry));
    Geometry->LevelCount = 4;
    for (Level = 0; Level < 4; ++Level)
    {
        Geometry->Levels[Level].IndexBitCount = 9;
        Geometry->Levels[Level].TableSizeInBytes = 4096;
    }
    Geometry->VirtualAddressBitCount = 48;
}

static VOID TestGeometryValidation(VOID)
{
    DXGK_GPUVA_GEOMETRY Geometry;
    NTSTATUS Status;

    InitFourLevel(&Geometry);
    Status = DxgkGpuVaCoreValidateGeometry(&Geometry);
    ok_eq_hex(Status, STATUS_SUCCESS);

    /* A declared VA width that disagrees with the levels is a miniport bug we
     * must catch here rather than by mapping into nowhere. */
    Geometry.VirtualAddressBitCount = 47;
    Status = DxgkGpuVaCoreValidateGeometry(&Geometry);
    ok_eq_hex(Status, STATUS_INVALID_PARAMETER);
    Geometry.VirtualAddressBitCount = 0;   /* 0 = do not cross-check */
    Status = DxgkGpuVaCoreValidateGeometry(&Geometry);
    ok_eq_hex(Status, STATUS_SUCCESS);

    InitFourLevel(&Geometry);
    Geometry.LevelCount = 0;
    { NTSTATUS Observed = DxgkGpuVaCoreValidateGeometry(&Geometry); ok_eq_hex(Observed, STATUS_INVALID_PARAMETER); }
    Geometry.LevelCount = DXGK_GPUVA_CORE_MAX_LEVELS + 1;
    { NTSTATUS Observed = DxgkGpuVaCoreValidateGeometry(&Geometry); ok_eq_hex(Observed, STATUS_INVALID_PARAMETER); }

    InitFourLevel(&Geometry);
    Geometry.Levels[1].IndexBitCount = 0;
    { NTSTATUS Observed = DxgkGpuVaCoreValidateGeometry(&Geometry); ok_eq_hex(Observed, STATUS_INVALID_PARAMETER); }

    /* A table too small for the entries its index width implies would be
     * indexed past the end of its own allocation. */
    InitFourLevel(&Geometry);
    Geometry.Levels[2].TableSizeInBytes = 256;   /* needs >= 512 */
    { NTSTATUS Observed = DxgkGpuVaCoreValidateGeometry(&Geometry); ok_eq_hex(Observed, STATUS_INVALID_PARAMETER); }

    /* Levels that together demand more than 64 bits cannot be indexed. */
    InitFourLevel(&Geometry);
    Geometry.VirtualAddressBitCount = 0;
    Geometry.Levels[0].IndexBitCount = 30;
    Geometry.Levels[1].IndexBitCount = 30;
    Geometry.Levels[2].IndexBitCount = 30;
    { NTSTATUS Observed = DxgkGpuVaCoreValidateGeometry(&Geometry); ok_eq_hex(Observed, STATUS_INVALID_PARAMETER); }
}

static VOID TestShiftsAndIndexing(VOID)
{
    DXGK_GPUVA_GEOMETRY Geometry;
    ULONGLONG Entries = 0;
    ULONGLONG Coverage = 0;
    ULONG Shift = 0;
    ULONG Index = 0;

    InitFourLevel(&Geometry);

    /* Level 0 indexes immediately above the page offset. */
    ok_bool_true(DxgkGpuVaCoreLevelShift(&Geometry, 0, &Shift), "level 0 shift");
    ok_eq_ulong(Shift, 12UL);
    ok_bool_true(DxgkGpuVaCoreLevelShift(&Geometry, 1, &Shift), "level 1 shift");
    ok_eq_ulong(Shift, 21UL);
    ok_bool_true(DxgkGpuVaCoreLevelShift(&Geometry, 2, &Shift), "level 2 shift");
    ok_eq_ulong(Shift, 30UL);
    ok_bool_true(DxgkGpuVaCoreLevelShift(&Geometry, 3, &Shift), "level 3 shift");
    ok_eq_ulong(Shift, 39UL);
    ok_bool_false(DxgkGpuVaCoreLevelShift(&Geometry, 4, &Shift), "past the top level");

    ok_bool_true(DxgkGpuVaCoreEntriesPerTable(&Geometry, 0, &Entries), "entries per table");
    ok_eq_ulonglong(Entries, 512ULL);
    ok_bool_false(DxgkGpuVaCoreEntriesPerTable(&Geometry, 9, &Entries), "bad level");

    ok_bool_true(DxgkGpuVaCoreCoveragePerEntry(&Geometry, 0, &Coverage), "level 0 covers a page");
    ok_eq_ulonglong(Coverage, 0x1000ULL);
    ok_bool_true(DxgkGpuVaCoreCoveragePerEntry(&Geometry, 1, &Coverage), "level 1 covers 2MB");
    ok_eq_ulonglong(Coverage, 0x200000ULL);
    ok_bool_true(DxgkGpuVaCoreCoveragePerEntry(&Geometry, 2, &Coverage), "level 2 covers 1GB");
    ok_eq_ulonglong(Coverage, 0x40000000ULL);

    /* Index extraction must mask to the level's width, not just shift. */
    ok_bool_true(DxgkGpuVaCorePteIndex(&Geometry, 0, 0, &Index), "zero VA");
    ok_eq_ulong(Index, 0UL);
    ok_bool_true(DxgkGpuVaCorePteIndex(&Geometry, 0x1000, 0, &Index), "second page");
    ok_eq_ulong(Index, 1UL);
    ok_bool_true(DxgkGpuVaCorePteIndex(&Geometry, 0x200000, 0, &Index), "2MB wraps level 0");
    ok_eq_ulong(Index, 0UL);
    ok_bool_true(DxgkGpuVaCorePteIndex(&Geometry, 0x200000, 1, &Index), "2MB is level 1 entry 1");
    ok_eq_ulong(Index, 1UL);
    ok_bool_true(DxgkGpuVaCorePteIndex(&Geometry, 0x40000000, 2, &Index), "1GB is level 2 entry 1");
    ok_eq_ulong(Index, 1UL);
    ok_bool_true(DxgkGpuVaCorePteIndex(&Geometry, 0x1FF000, 0, &Index), "last entry of level 0");
    ok_eq_ulong(Index, 511UL);
}

static VOID TestRepresentableAndTableCount(VOID)
{
    DXGK_GPUVA_GEOMETRY Geometry;
    ULONGLONG Tables = 0;

    InitFourLevel(&Geometry);

    /* 48 bits of VA: anything above must be refused, not truncated. */
    ok_bool_true(DxgkGpuVaCoreAddressIsRepresentable(&Geometry, 0), "zero");
    ok_bool_true(DxgkGpuVaCoreAddressIsRepresentable(&Geometry, (1ULL << 48) - 1), "top of range");
    ok_bool_false(DxgkGpuVaCoreAddressIsRepresentable(&Geometry, 1ULL << 48), "one past the top");
    ok_bool_false(DxgkGpuVaCoreAddressIsRepresentable(&Geometry, MAXULONGLONG), "max");

    /* How many tables at a level a range touches, which is what the paging
     * path must allocate before it can map. */
    ok_bool_true(DxgkGpuVaCoreTableCountForRange(&Geometry, 0, 0, 0x1000, &Tables), "one page");
    ok_eq_ulonglong(Tables, 1ULL);
    ok_bool_true(DxgkGpuVaCoreTableCountForRange(&Geometry, 1, 0, 0x200000, &Tables), "exactly one 2MB span");
    ok_eq_ulonglong(Tables, 1ULL);
    ok_bool_true(DxgkGpuVaCoreTableCountForRange(&Geometry, 1, 0x1FF000, 0x2000, &Tables), "straddles a 2MB boundary");
    ok_eq_ulonglong(Tables, 2ULL);
    ok_bool_true(DxgkGpuVaCoreTableCountForRange(&Geometry, 1, 0, 0x400000, &Tables), "two full 2MB spans");
    ok_eq_ulonglong(Tables, 2ULL);
    ok_bool_false(DxgkGpuVaCoreTableCountForRange(&Geometry, 1, 0, 0, &Tables), "zero size");
    ok_bool_false(DxgkGpuVaCoreTableCountForRange(&Geometry, 9, 0, 0x1000, &Tables), "bad level");
}

static VOID
TestTableUpdateMode(VOID)
{
    ok_eq_ulong(DxgkGpuVaCoreTableUpdateMode(DXGK_GPUVA_CORE_UPDATE_GPU_PHYSICAL, FALSE, FALSE), DXGK_GPUVA_CORE_UPDATE_GPU_PHYSICAL);
    ok_eq_ulong(DxgkGpuVaCoreTableUpdateMode(DXGK_GPUVA_CORE_UPDATE_GPU_PHYSICAL, TRUE, FALSE), DXGK_GPUVA_CORE_UPDATE_GPU_PHYSICAL);
    ok_eq_ulong(DxgkGpuVaCoreTableUpdateMode(DXGK_GPUVA_CORE_UPDATE_GPU_VIRTUAL, TRUE, FALSE), DXGK_GPUVA_CORE_UPDATE_GPU_VIRTUAL);
    ok_eq_ulong(DxgkGpuVaCoreTableUpdateMode(DXGK_GPUVA_CORE_UPDATE_GPU_VIRTUAL, FALSE, FALSE), DXGK_GPUVA_CORE_UPDATE_CPU_VIRTUAL);
    ok_eq_ulong(DxgkGpuVaCoreTableUpdateMode(DXGK_GPUVA_CORE_UPDATE_CPU_VIRTUAL, FALSE, FALSE), DXGK_GPUVA_CORE_UPDATE_CPU_VIRTUAL);
    ok_eq_ulong(DxgkGpuVaCoreTableUpdateMode(DXGK_GPUVA_CORE_UPDATE_CPU_VIRTUAL, TRUE, FALSE), DXGK_GPUVA_CORE_UPDATE_GPU_VIRTUAL);

    ok_eq_ulong(DxgkGpuVaCoreTableUpdateMode(DXGK_GPUVA_CORE_UPDATE_GPU_PHYSICAL, FALSE, TRUE), DXGK_GPUVA_CORE_UPDATE_CPU_VIRTUAL);
    ok_eq_ulong(DxgkGpuVaCoreTableUpdateMode(DXGK_GPUVA_CORE_UPDATE_GPU_PHYSICAL, TRUE, TRUE), DXGK_GPUVA_CORE_UPDATE_CPU_VIRTUAL);
    ok_eq_ulong(DxgkGpuVaCoreTableUpdateMode(DXGK_GPUVA_CORE_UPDATE_GPU_VIRTUAL, TRUE, TRUE), DXGK_GPUVA_CORE_UPDATE_CPU_VIRTUAL);
    ok_eq_ulong(DxgkGpuVaCoreTableUpdateMode(DXGK_GPUVA_CORE_UPDATE_CPU_VIRTUAL, FALSE, TRUE), DXGK_GPUVA_CORE_UPDATE_CPU_VIRTUAL);
}

static VOID
TestTableCpuMapping(VOID)
{
    ok_eq_bool(DxgkGpuVaCoreTableNeedsCpuMapping(DXGK_GPUVA_CORE_UPDATE_GPU_PHYSICAL, FALSE), FALSE);
    ok_eq_bool(DxgkGpuVaCoreTableNeedsCpuMapping(DXGK_GPUVA_CORE_UPDATE_GPU_PHYSICAL, TRUE), TRUE);
    ok_eq_bool(DxgkGpuVaCoreTableNeedsCpuMapping(DXGK_GPUVA_CORE_UPDATE_GPU_VIRTUAL, FALSE), TRUE);
    ok_eq_bool(DxgkGpuVaCoreTableNeedsCpuMapping(DXGK_GPUVA_CORE_UPDATE_GPU_VIRTUAL, TRUE), TRUE);
    ok_eq_bool(DxgkGpuVaCoreTableNeedsCpuMapping(DXGK_GPUVA_CORE_UPDATE_CPU_VIRTUAL, FALSE), TRUE);
    ok_eq_bool(DxgkGpuVaCoreTableNeedsCpuMapping(DXGK_GPUVA_CORE_UPDATE_CPU_VIRTUAL, TRUE), TRUE);

    ok_eq_bool(DxgkGpuVaCoreUsesPagingProcessVa(DXGK_GPUVA_CORE_UPDATE_CPU_VIRTUAL), FALSE);
    ok_eq_bool(DxgkGpuVaCoreUsesPagingProcessVa(DXGK_GPUVA_CORE_UPDATE_GPU_VIRTUAL), TRUE);
    ok_eq_bool(DxgkGpuVaCoreUsesPagingProcessVa(DXGK_GPUVA_CORE_UPDATE_GPU_PHYSICAL), TRUE);
}

static VOID
Test64KBEntries(VOID)
{
    ok_eq_int(DxgkGpuVaCore64KBEntries(FALSE, 1, FALSE), DxgkGpuVa64KBEntriesNone);
    ok_eq_int(DxgkGpuVaCore64KBEntries(FALSE, 1, TRUE), DxgkGpuVa64KBEntriesNone);
    ok_eq_int(DxgkGpuVaCore64KBEntries(TRUE, 1, FALSE), DxgkGpuVa64KBEntriesTableHalf);
    ok_eq_int(DxgkGpuVaCore64KBEntries(TRUE, 0, FALSE), DxgkGpuVa64KBEntriesNone);
    ok_eq_int(DxgkGpuVaCore64KBEntries(TRUE, 2, FALSE), DxgkGpuVa64KBEntriesNone);
    ok_eq_int(DxgkGpuVaCore64KBEntries(TRUE, 0, TRUE), DxgkGpuVa64KBEntriesZeroPte);
    ok_eq_int(DxgkGpuVaCore64KBEntries(TRUE, 1, TRUE), DxgkGpuVa64KBEntriesZeroPte);
    ok_eq_int(DxgkGpuVaCore64KBEntries(TRUE, 3, TRUE), DxgkGpuVa64KBEntriesZeroPte);
}

static VOID
TestNextWriteRun(VOID)
{
    ULONGLONG Entries[6 * 2] = { 0 };
    ULONGLONG Entries64KB[6 * 2] = { 0 };
    ULONG Cursor;
    ULONG Run;

    Entries[1 * 2] = 0x1001;
    Entries[2 * 2 + 1] = 0x10;
    Entries64KB[4 * 2] = 0x2001;

    Cursor = 0;
    ok_bool_true(DxgkGpuVaCoreNextWriteRun(Entries, NULL, 6, FALSE, &Cursor, &Run), "not zero-filled");
    ok_eq_ulong(Cursor, 0UL);
    ok_eq_ulong(Run, 6UL);

    Cursor = 0;
    ok_bool_true(DxgkGpuVaCoreNextWriteRun(Entries, NULL, 6, TRUE, &Cursor, &Run), "first run");
    ok_eq_ulong(Cursor, 1UL);
    ok_eq_ulong(Run, 2UL);
    Cursor += Run;
    ok_bool_false(DxgkGpuVaCoreNextWriteRun(Entries, NULL, 6, TRUE, &Cursor, &Run), "no 64KB entries");
    ok_eq_ulong(Cursor, 6UL);
    ok_eq_ulong(Run, 0UL);

    Cursor = 3;
    ok_bool_true(DxgkGpuVaCoreNextWriteRun(Entries, Entries64KB, 6, TRUE, &Cursor, &Run), "64KB run");
    ok_eq_ulong(Cursor, 4UL);
    ok_eq_ulong(Run, 1UL);
    Cursor += Run;
    ok_bool_false(DxgkGpuVaCoreNextWriteRun(Entries, Entries64KB, 6, TRUE, &Cursor, &Run), "tail");
    ok_eq_ulong(Cursor, 6UL);

    RtlZeroMemory(Entries, sizeof(Entries));
    Cursor = 0;
    ok_bool_false(DxgkGpuVaCoreNextWriteRun(Entries, NULL, 6, TRUE, &Cursor, &Run), "all zero");
    ok_eq_ulong(Cursor, 6UL);
    ok_eq_ulong(Run, 0UL);
    Cursor = 6;
    ok_bool_false(DxgkGpuVaCoreNextWriteRun(Entries, NULL, 6, FALSE, &Cursor, &Run), "cursor at end");
    ok_bool_false(DxgkGpuVaCoreNextWriteRun(NULL, NULL, 6, FALSE, &Cursor, &Run), "no entries");
}

static VOID
TestTableSnapshot(VOID)
{
    ULONG State;

    /* A table created after the flush placed the pending ones is placed first. */
    for (State = 0; State < 8; ++State)
        ok_eq_int(DxgkGpuVaCoreTableSnapshot(TRUE, (State & 1) != 0, (State & 2) != 0, (State & 4) != 0),
                  DxgkGpuVaTableSnapshotAwaitPlacement);

    ok_eq_int(DxgkGpuVaCoreTableSnapshot(FALSE, TRUE, FALSE, FALSE), DxgkGpuVaTableSnapshotWhole);
    ok_eq_int(DxgkGpuVaCoreTableSnapshot(FALSE, TRUE, TRUE, TRUE), DxgkGpuVaTableSnapshotWhole);
    ok_eq_int(DxgkGpuVaCoreTableSnapshot(FALSE, FALSE, TRUE, FALSE), DxgkGpuVaTableSnapshotSpan);
    ok_eq_int(DxgkGpuVaCoreTableSnapshot(FALSE, FALSE, TRUE, TRUE), DxgkGpuVaTableSnapshotSpan);
    ok_eq_int(DxgkGpuVaCoreTableSnapshot(FALSE, FALSE, FALSE, TRUE), DxgkGpuVaTableSnapshotDirty);
    ok_eq_int(DxgkGpuVaCoreTableSnapshot(FALSE, FALSE, FALSE, FALSE), DxgkGpuVaTableSnapshotNone);
}

static VOID
TestResizableTwoLevelRoot(VOID)
{
    DXGK_GPUVA_GEOMETRY Geometry;
    ULONGLONG Entries = 0;
    ULONGLONG Coverage = 0;
    ULONG FullRootBits = 0xDEADBEEF;
    ULONG Shift = 0;
    ULONG Index = 0;

    /* Bare-metal NVIDIA Kepler GK208 (GT 730) geometry: 40-bit VA, 2 levels,
     * 14 leaf index bits, and a resizable root declared with 0 bits / 0 bytes. */
    ok_bool_true(DxgkGpuVaCoreResizableRootIndexBits(2, 40, 14, 0, &FullRootBits),
                 "2-level 40-bit VA with 14 leaf bits and 0 declared root bits");
    ok_eq_ulong(FullRootBits, 14UL);

    /* Partial initial root width and full-width declarations resolve to 14 bits. */
    FullRootBits = 0;
    ok_bool_true(DxgkGpuVaCoreResizableRootIndexBits(2, 40, 14, 4, &FullRootBits),
                 "partial initial root bit count");
    ok_eq_ulong(FullRootBits, 14UL);

    FullRootBits = 0;
    ok_bool_true(DxgkGpuVaCoreResizableRootIndexBits(2, 40, 14, 14, &FullRootBits),
                 "full declared root bit count");
    ok_eq_ulong(FullRootBits, 14UL);

    /* Invalid configurations must fail and clear *FullRootIndexBitCount. */
    FullRootBits = 99;
    ok_bool_false(DxgkGpuVaCoreResizableRootIndexBits(1, 40, 14, 0, &FullRootBits), "1 level");
    ok_eq_ulong(FullRootBits, 0UL);
    FullRootBits = 99;
    ok_bool_false(DxgkGpuVaCoreResizableRootIndexBits(3, 40, 14, 0, &FullRootBits), "3 levels");
    ok_eq_ulong(FullRootBits, 0UL);
    FullRootBits = 99;
    ok_bool_false(DxgkGpuVaCoreResizableRootIndexBits(4, 48, 9, 0, &FullRootBits), "4 levels");
    ok_eq_ulong(FullRootBits, 0UL);
    FullRootBits = 99;
    ok_bool_false(DxgkGpuVaCoreResizableRootIndexBits(2, 40, 0, 0, &FullRootBits), "zero leaf bits");
    ok_eq_ulong(FullRootBits, 0UL);
    FullRootBits = 99;
    ok_bool_false(DxgkGpuVaCoreResizableRootIndexBits(2, 40, 32, 0, &FullRootBits), "32 leaf bits");
    ok_eq_ulong(FullRootBits, 0UL);
    FullRootBits = 99;
    ok_bool_false(DxgkGpuVaCoreResizableRootIndexBits(2, 26, 14, 0, &FullRootBits), "no bits above leaf");
    ok_eq_ulong(FullRootBits, 0UL);
    FullRootBits = 99;
    ok_bool_false(DxgkGpuVaCoreResizableRootIndexBits(2, 60, 14, 0, &FullRootBits), "remaining >= 32");
    ok_eq_ulong(FullRootBits, 0UL);
    FullRootBits = 99;
    ok_bool_false(DxgkGpuVaCoreResizableRootIndexBits(2, 40, 14, 15, &FullRootBits), "declared > remaining");
    ok_eq_ulong(FullRootBits, 0UL);

    /* Validate the resolved 2-level 40-bit geometry end-to-end. */
    RtlZeroMemory(&Geometry, sizeof(Geometry));
    Geometry.LevelCount = 2;
    Geometry.Levels[0].IndexBitCount = 14;
    Geometry.Levels[0].TableSizeInBytes = 0x20000;
    Geometry.Levels[1].IndexBitCount = 14;
    Geometry.Levels[1].TableSizeInBytes = 0x20000;
    Geometry.VirtualAddressBitCount = 40;

    ok_eq_hex(DxgkGpuVaCoreValidateGeometry(&Geometry), STATUS_SUCCESS);
    ok_bool_true(DxgkGpuVaCoreLevelShift(&Geometry, 0, &Shift), "2-level leaf shift");
    ok_eq_ulong(Shift, 12UL);
    ok_bool_true(DxgkGpuVaCoreLevelShift(&Geometry, 1, &Shift), "2-level root shift");
    ok_eq_ulong(Shift, 26UL);
    ok_bool_true(DxgkGpuVaCoreEntriesPerTable(&Geometry, 1, &Entries), "2-level root entries");
    ok_eq_ulonglong(Entries, 16384ULL);
    ok_bool_true(DxgkGpuVaCoreCoveragePerEntry(&Geometry, 1, &Coverage), "2-level root entry coverage");
    ok_eq_ulonglong(Coverage, 0x4000000ULL);
    ok_bool_true(DxgkGpuVaCorePteIndex(&Geometry, 0x4000000ULL, 1, &Index), "64MB root index");
    ok_eq_ulong(Index, 1UL);
    ok_bool_true(DxgkGpuVaCorePteIndex(&Geometry, 0x4000000ULL, 0, &Index), "64MB leaf index");
    ok_eq_ulong(Index, 0UL);
}

START_TEST(DxgkGpuVaPageTable)
{
    TestTableSnapshot();
    TestTableUpdateMode();
    Test64KBEntries();
    TestNextWriteRun();
    TestTableCpuMapping();
    TestGeometryValidation();
    TestShiftsAndIndexing();
    TestRepresentableAndTableCount();
    TestResizableTwoLevelRoot();
}

/* EOF */
