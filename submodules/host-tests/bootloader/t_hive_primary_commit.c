/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Exercise primary hive commit barriers and retries after I/O failure.
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */

#include <stdio.h>
#include <stdlib.h>
#include "cmlib.h"

static UCHAR Pending[2 * HBLOCK_SIZE], Durable[2 * HBLOCK_SIZE];
static UCHAR Data[HBLOCK_SIZE] __attribute__((aligned(16)));
static ULONG Operation, FailAt;

PVOID NTAPI CmpAllocate(SIZE_T Size, BOOLEAN Paged, ULONG Tag)
{
    return calloc(1, Size);
}

VOID NTAPI CmpFree(PVOID Buffer, ULONG Quota)
{
    free(Buffer);
}

static BOOLEAN CMAPI
Write(PHHIVE Hive, ULONG Type, PULONG Offset, PVOID Buffer, SIZE_T Size)
{
    if (Type == HFILE_TYPE_LOG)
        return TRUE;
    if (++Operation == FailAt)
        return FALSE;
    if (*Offset > sizeof(Pending) || Size > sizeof(Pending) - *Offset)
        abort();
    memcpy(Pending + *Offset, Buffer, Size);
    return TRUE;
}

BOOLEAN CMAPI
CmpFileFlush(PHHIVE Hive, ULONG Type, PLARGE_INTEGER Offset, ULONG Length)
{
    if (Type == HFILE_TYPE_LOG)
        return TRUE;
    if (++Operation == FailAt)
        return FALSE;
    memcpy(Durable, Pending, sizeof(Durable));
    return TRUE;
}

static int
CheckCommit(ULONG Failure, BOOLEAN Recovering)
{
    HHIVE Hive = {0};
    HBASE_BLOCK Base = {0}, DiskHeader;
    HMAP_TABLE Table = {0};
    HMAP_DIRECTORY Directory = {0};
    ULONG Bits = 1;
    ULONG Steps = Recovering ? 4 : 6;
    BOOLEAN (CMAPI *Sync)(PHHIVE) = Recovering ? HvSyncHiveFromRecover : HvSyncHive;

    Base.Signature = HV_HBLOCK_SIGNATURE;
    Base.Format = HBASE_FORMAT_MEMORY;
    Base.Major = HSYS_MAJOR;
    Base.Length = sizeof(Data);
    Base.Sequence1 = Base.Sequence2 = 17;
    Base.CheckSum = HvpHiveHeaderChecksum(&Base);
    Hive.Signature = HV_HHIVE_SIGNATURE;
    Hive.BaseBlock = &Base;
    Hive.Allocate = CmpAllocate;
    Hive.Free = CmpFree;
    Hive.FileWrite = Write;
    Hive.Storage[Stable].Length = sizeof(Data);
    Hive.Storage[Stable].Map = &Directory;
    Directory.Directory[0] = &Table;
    Table.Table[0].PermanentBinAddress = (ULONG_PTR)Data;
    RtlInitializeBitMap(&Hive.DirtyVector, &Bits, 32);
    Hive.DirtyCount = 1;

    memset(Pending, 0, sizeof(Pending));
    DiskHeader = Base;
    if (Recovering)
    {
        ++DiskHeader.Sequence1;
        DiskHeader.CheckSum = HvpHiveHeaderChecksum(&DiskHeader);
    }
    memcpy(Pending, &DiskHeader, sizeof(DiskHeader));
    memcpy(Durable, Pending, sizeof(Durable));
    memset(Data, 0x5a, sizeof(Data));
    Operation = 0;
    FailAt = Failure;
    if (Failure)
    {
        if (Sync(&Hive) || Operation != Failure || Bits != 1 || Hive.DirtyCount != 1 ||
            Base.Sequence1 != 17 || Base.Sequence2 != 17 || Base.CheckSum != HvpHiveHeaderChecksum(&Base))
            return 1;

        memcpy(&DiskHeader, Durable, sizeof(DiskHeader));
        if (DiskHeader.Sequence2 != 17 || DiskHeader.Sequence1 != (Recovering || Failure > 2 ? 18 : 17))
            return 1;
        Operation = FailAt = 0;
    }
    if (!Sync(&Hive) || Operation != Steps ||
        Bits != (ULONG)Recovering || Hive.DirtyCount != (ULONG)Recovering)
        return 1;
    memcpy(&DiskHeader, Durable, sizeof(DiskHeader));
    return DiskHeader.Sequence1 != 18 || DiskHeader.Sequence2 != 18 ||
           DiskHeader.CheckSum != HvpHiveHeaderChecksum(&DiskHeader) ||
           memcmp(Durable + HBLOCK_SIZE, Data, sizeof(Data)) != 0;
}

int main(void)
{
    ULONG Failure;
    int Failures = 0;
    for (Failure = 0; Failure <= 6; ++Failure)
    {
        if (CheckCommit(Failure, FALSE))
        {
            fprintf(stderr, "Primary hive commit failed at I/O case %u\n", Failure);
            ++Failures;
        }
    }
    for (Failure = 0; Failure <= 4; ++Failure)
    {
        if (CheckCommit(Failure, TRUE))
        {
            fprintf(stderr, "Recovered hive commit failed at I/O case %u\n", Failure);
            ++Failures;
        }
    }
    return Failures != 0;
}
