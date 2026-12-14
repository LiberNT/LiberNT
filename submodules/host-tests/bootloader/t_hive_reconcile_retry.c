/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Replay a logged hive after an ambiguous commit and interrupted retry.
 * COPYRIGHT:   Copyright 2026 Igor Zateryukin <xor2003@users.noreply.github.com>
 */

#include <stdio.h>
#include <stdlib.h>
#include "cmlib.h"
#include <debug.h>

/* Keep the host type definitions but exercise the kernel's logged writer. */
#undef CMLIB_HOST
#undef _BLDR_

BOOLEAN NTAPI IoSetThreadHardErrorMode(BOOLEAN Mode) { return FALSE; }
ULONG CMAPI HvpQueryFileSize(PHHIVE Hive, ULONG Type) { abort(); }
BOOLEAN NTAPI CmpFileSetSize(PHHIVE Hive, ULONG Type, ULONG Size, ULONG OldSize) { abort(); }

static ULONG
RtlNumberOfSetBits(PRTL_BITMAP Bitmap)
{
    ULONG Index, Count = 0;
    for (Index = 0; Index < Bitmap->SizeOfBitMap; ++Index)
        Count += RtlCheckBit(Bitmap, Index);
    return Count;
}

/* The packed hive timestamp is not naturally aligned for the host RTL stub. */
#define KeQuerySystemTime(Time) memset((Time), 0, sizeof(LARGE_INTEGER))
#include "hivewrt.c"

static BOOLEAN FailAllocation, FailMarkerFlush;

PVOID NTAPI
CmpAllocate(SIZE_T Size, BOOLEAN Paged, ULONG Tag)
{
    return FailAllocation ? NULL : calloc(1, Size);
}

VOID NTAPI CmpFree(PVOID Buffer, ULONG Quota) { free(Buffer); }

static UCHAR Data[2 * HBLOCK_SIZE] __attribute__((aligned(16)));
static UCHAR Log[12 * HBLOCK_SIZE] __attribute__((aligned(16)));
static UCHAR Primary[3 * HBLOCK_SIZE] __attribute__((aligned(16)));
static BOOLEAN FailCleanFlush, FailSecondBlock;
static ULONG LogBytes, DirtyHeaders, DataWrites;

static BOOLEAN CMAPI
Write(PHHIVE Hive, ULONG Type, PULONG Offset, PVOID Buffer, SIZE_T Size)
{
    if (Type == HFILE_TYPE_LOG)
    {
        if (*Offset != Hive->CurrentLogOffset || *Offset > sizeof(Log) || Size > sizeof(Log) - *Offset)
            abort();
        memcpy(Log + *Offset, Buffer, Size);
        LogBytes = *Offset + Size;
        return TRUE;
    }
    if (Type != HFILE_TYPE_PRIMARY || Size != HBLOCK_SIZE || *Offset > sizeof(Primary) - Size)
        abort();

    if (!*Offset)
    {
        PHBASE_BLOCK Header = Buffer;
        if (Header->Sequence1 != Header->Sequence2)
            ++DirtyHeaders;
    }
    else
    {
        if (FailSecondBlock && *Offset == 2 * HBLOCK_SIZE)
            return FALSE;
        ++DataWrites;
    }
    /* A write can reach stable media even if the next flush reports failure. */
    memcpy(Primary + *Offset, Buffer, Size);
    return TRUE;
}

BOOLEAN CMAPI
CmpFileFlush(PHHIVE Hive, ULONG Type, PLARGE_INTEGER Offset, ULONG Length)
{
    PHBASE_BLOCK Header = (PHBASE_BLOCK)Primary;
    if (Type == HFILE_TYPE_LOG)
        return TRUE;
    return Header->Sequence1 == Header->Sequence2 ? !FailCleanFlush : !FailMarkerFlush;
}

#define CHECK(Condition) do { if (!(Condition)) { \
    fprintf(stderr, "Line %d: %s\n", __LINE__, #Condition); return 1; } } while (0)

int main(int argc, char **argv)
{
    CMHIVE CmHive = {0};
    PHHIVE Hive = &CmHive.Hive;
    HBASE_BLOCK Base = {0};
    PHBASE_BLOCK Header = (PHBASE_BLOCK)Primary;
    HMAP_TABLE Table = {0};
    HMAP_DIRECTORY Directory = {0};
    ULONG Bits[2] = {3, 0}, Pending = 0, Length, Applied = 0, PreviousOffset;
    RTL_BITMAP Replay;
    UCHAR Image[sizeof(Primary)] __attribute__((aligned(16)));

    Base.Signature = HV_HBLOCK_SIGNATURE;
    Base.Format = HBASE_FORMAT_MEMORY;
    Base.Major = HSYS_MAJOR;
    Base.Length = sizeof(Data);
    Base.Sequence1 = Base.Sequence2 = 17;
    Base.CheckSum = HvpHiveHeaderChecksum(&Base);
    CmHive.FileHandles[HFILE_TYPE_LOG] = (HANDLE)Log;
    CmHive.LogFileSizes[0].QuadPart = sizeof(Log);
    Hive->Signature = HV_HHIVE_SIGNATURE;
    Hive->BaseBlock = &Base;
    Hive->Allocate = CmpAllocate;
    Hive->Free = CmpFree;
    Hive->FileWrite = Write;
    Hive->Storage[Stable].Length = sizeof(Data);
    Hive->Storage[Stable].Map = &Directory;
    Directory.Directory[0] = &Table;
    Table.Table[0].PermanentBinAddress = (ULONG_PTR)Data;
    Table.Table[1].PermanentBinAddress = (ULONG_PTR)(Data + HBLOCK_SIZE);
    RtlInitializeBitMap(&Hive->DirtyVector, Bits, 32);
    RtlInitializeBitMap(&Hive->UnreconciledVector, &Pending, 32);
    Hive->DirtyCount = 2;

    /* Two entries put the first log sequence behind the current generation. */
    memset(Data, 0x11, sizeof(Data));
    CHECK(HvSyncHive(Hive));
    memset(Data, 0x22, sizeof(Data));
    Bits[0] = 3;
    Hive->DirtyCount = 2;
    FailCleanFlush = TRUE;
    CHECK(!HvReconcileHive(Hive));
    CHECK(DirtyHeaders == 1 && DataWrites == 2 && Pending == 3 && !Bits[0]);
    CHECK(Header->Sequence1 == 20 && Header->Sequence2 == 20);
    CHECK(Header->CheckSum == HvpHiveHeaderChecksum(Header));
    CHECK(!memcmp(Primary + HBLOCK_SIZE, Data, sizeof(Data)));

    /* A writer changes both blocks before the next forced flush. */
    memset(Data, 0x33, sizeof(Data));
    Bits[0] = 3;
    Hive->DirtyCount = 2;
    FailCleanFlush = FALSE;
    if (argc == 2 && !strcmp(argv[1], "barriers"))
    {
        /* A failed bitmap expansion must not write unlogged changes. */
        PreviousOffset = Hive->CurrentLogOffset;
        Hive->DirtyVector.SizeOfBitMap = 64;
        FailAllocation = TRUE;
        CHECK(!HvReconcileHive(Hive));
        CHECK(DataWrites == 2 && Pending == 3 && Bits[0] == 3);
        CHECK(Hive->CurrentLogOffset == PreviousOffset && LogBytes == PreviousOffset);
        FailAllocation = FALSE;
        Hive->DirtyVector.SizeOfBitMap = 32;

        /* Do not acknowledge the append until its marker is durable. */
        FailMarkerFlush = TRUE;
        CHECK(!HvReconcileHive(Hive));
        CHECK(DataWrites == 2 && Pending == 3 && Bits[0] == 3);
        CHECK(Hive->CurrentLogOffset == PreviousOffset && LogBytes > PreviousOffset);
        CHECK(DirtyHeaders == 2);
        FailMarkerFlush = FALSE;
    }
    FailSecondBlock = TRUE;
    CHECK(!HvReconcileHive(Hive));
    CHECK(DataWrites == 3 && Pending == 3 && !Bits[0]);
    CHECK(Primary[HBLOCK_SIZE] == 0x33 && Primary[2 * HBLOCK_SIZE] == 0x22);
    CHECK(Header->Sequence1 != Header->Sequence2);
    CHECK(DirtyHeaders == (argc == 2 ? 3 : 2));
    CHECK(Header->CheckSum == HvpHiveHeaderChecksum(Header));
    CHECK(Hive->CurrentLogOffset == LogBytes);

    /* Simulate restart using only persisted bytes and the production reader. */
    memcpy(Image, Primary, sizeof(Image));
    RtlInitializeBitMap(&Replay, &Applied, 32);
    CHECK(HvpApplyIncrementalLog((PHBASE_BLOCK)Image, sizeof(Data), Log, LogBytes,
                                 TRUE, &Replay, &Length));
    CHECK(Applied == 3 && Length == sizeof(Data));
    CHECK(!memcmp(Image + HBLOCK_SIZE, Data, sizeof(Data)));

    FailSecondBlock = FALSE;
    CHECK(HvReconcileHive(Hive));
    CHECK(!Hive->CurrentLogOffset && !Pending && !Hive->UnreconciledCount);
    CHECK(Header->Sequence1 == 21 && Header->Sequence2 == 21);
    CHECK(!memcmp(Primary + HBLOCK_SIZE, Data, sizeof(Data)));
    return 0;
}
