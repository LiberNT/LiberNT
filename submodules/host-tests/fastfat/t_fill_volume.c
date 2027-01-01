/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Allocation from fragmented FAT volumes up to the last free cluster
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/filesystems/fastfat/fatprocs.h"
#include "drivers/filesystems/fastfat/allocsup.c"
#include <hostrt.h>

#define RESERVED 32
#define MOST_CLUSTERS 140000
#define FAT_BYTES (RESERVED * 512 + (MOST_CLUSTERS + 2) * 4 + 2 * PAGE_SIZE)
#define FILES 512
#define RUNS 1024

typedef struct _FILE_MAP
{
    LARGE_MCB Mcb;
    ULONG Count;
    struct { VBO Vbo; LBO Lbo; ULONG Size; } Runs[RUNS];
} FILE_MAP, *PFILE_MAP;

FAT_DATA FatData;
BOOLEAN FatTestRaisedStatus;
LARGE_INTEGER FatMaxLarge = {.QuadPart = MAXLONGLONG};
static VCB Vcb;
static IRP_CONTEXT Context;
static FILE_OBJECT VolumeFile;
static UCHAR Volume[FAT_BYTES] __attribute__((aligned(PAGE_SIZE)));
static FILE_MAP Files[FILES];
static ULONG Clusters, Pins, Stops, WritesLeft;
static const char *Step;

/* Outside allocsup.c: the volume file, the run maps and the longest free run */

VOID FatReadVolumeFile(PIRP_CONTEXT IrpContext, PVCB Volume_, VBO Offset, ULONG Size, PBCB *Bcb, PVOID *Buffer)
{
    HOST_CHECK(Offset + Size <= sizeof(Volume));
    *Buffer = Volume + Offset;
    *Bcb = &Pins;
    DbgDoit(IrpContext->PinCount++)
    Pins++;
}

VOID FatPrepareWriteVolumeFile(PIRP_CONTEXT IrpContext, PVCB Volume_, VBO Offset, ULONG Size, PBCB *Bcb,
                               PVOID *Buffer, BOOLEAN Reversible, BOOLEAN Zero)
{
    if (WritesLeft != 0 && --WritesLeft == 0)
        FatRaiseStatus(IrpContext, STATUS_IO_DEVICE_ERROR);
    FatReadVolumeFile(IrpContext, Volume_, Offset, Size, Bcb, Buffer);
}

VOID NTAPI CcUnpinData(PVOID Bcb)
{
    HOST_CHECK(Bcb == &Pins && Pins > 0);
    Pins--;
}

VOID FatInitializeCacheMap(PFILE_OBJECT File, PCC_FILE_SIZES Sizes, BOOLEAN PinAccess,
                           PCACHE_MANAGER_CALLBACKS Callbacks, PVOID Context_) { }

NTSTATUS FatPrefetchPages(PIRP_CONTEXT IrpContext, PFILE_OBJECT File, ULONG Page, ULONG Count)
{
    return STATUS_SUCCESS;
}

/* Pool blocks are multiples of 16 bytes: the bitmap routines reach the last word of a bitmap counted in bytes */
PVOID NTAPI FsRtlAllocatePoolWithTag(POOL_TYPE Type, ULONG Size, ULONG Tag)
{
    return ExAllocatePoolWithTag(Type, ALIGN_UP_BY(Size, 16), Tag);
}

static PFILE_MAP MapOf(PLARGE_MCB Mcb)
{
    ULONG_PTR Offset = (ULONG_PTR)Mcb - (ULONG_PTR)Files;
    return Offset < sizeof(Files) ? &Files[Offset / sizeof(FILE_MAP)] : NULL;
}

BOOLEAN FatAddMcbEntry(PVCB Volume_, PLARGE_MCB Mcb, VBO Vbo, LBO Lbo, ULONG Size)
{
    PFILE_MAP Map = MapOf(Mcb);
    ULONG Last;

    if (Map == NULL)
        return TRUE;
    Last = Map->Count - 1;
    HOST_CHECK(Vbo == (Map->Count ? Map->Runs[Last].Vbo + Map->Runs[Last].Size : 0));
    if (Map->Count && Map->Runs[Last].Lbo + Map->Runs[Last].Size == Lbo)
    {
        Map->Runs[Last].Size += Size;
        return TRUE;
    }
    HOST_CHECK(Map->Count < RUNS);
    Map->Runs[Map->Count].Vbo = Vbo;
    Map->Runs[Map->Count].Lbo = Lbo;
    Map->Runs[Map->Count++].Size = Size;
    return TRUE;
}

VOID FatRemoveMcbEntry(PVCB Volume_, PLARGE_MCB Mcb, VBO Vbo, ULONG Size)
{
    PFILE_MAP Map = MapOf(Mcb);

    if (Map == NULL)
        return;
    while (Map->Count && Map->Runs[Map->Count - 1].Vbo >= Vbo)
        Map->Count--;
    if (Map->Count && Map->Runs[Map->Count - 1].Vbo + Map->Runs[Map->Count - 1].Size > Vbo)
        Map->Runs[Map->Count - 1].Size = Vbo - Map->Runs[Map->Count - 1].Vbo;
}

BOOLEAN FatGetNextMcbEntry(PVCB Volume_, PLARGE_MCB Mcb, ULONG Index, PVBO Vbo, PLBO Lbo, PULONG Size)
{
    PFILE_MAP Map = MapOf(Mcb);

    if (Index >= Map->Count)
        return FALSE;
    *Vbo = Map->Runs[Index].Vbo;
    *Lbo = Map->Runs[Index].Lbo;
    *Size = Map->Runs[Index].Size;
    return TRUE;
}

ULONG NTAPI FsRtlNumberOfRunsInLargeMcb(PLARGE_MCB Mcb)
{
    return MapOf(Mcb)->Count;
}

/* The driver's names stand for the checking wrappers of dbgbitmap.h, which call these */
#undef PRTL_BITMAP
#undef RtlNumberOfSetBits
#undef RtlFindLongestRunClear

ULONG NTAPI RtlNumberOfSetBits(PRTL_BITMAP BitMap)
{
    ULONG Word, Bits = BitMap->SizeOfBitMap, Set = 0;

    for (Word = 0; Bits >= 32; Word++, Bits -= 32)
        Set += __builtin_popcount(BitMap->Buffer[Word]);
    return Bits ? Set + __builtin_popcount(BitMap->Buffer[Word] << (32 - Bits)) : Set;
}

ULONG NTAPI RtlFindLongestRunClear(PRTL_BITMAP BitMap, PULONG Start)
{
    ULONG Bit, Run = 0, Longest = 0;

    for (Bit = 0; Bit < BitMap->SizeOfBitMap; Bit++)
    {
        Run = (BitMap->Buffer[Bit / 32] >> (Bit % 32)) & 1 ? 0 : Run + 1;
        if (Run > Longest)
        {
            Longest = Run;
            *Start = Bit + 1 - Run;
        }
    }
    return Longest;
}

/* A stop becomes an exception, so that the test goes on with the next case */
VOID NTAPI KeBugCheckEx(ULONG Code, ULONG_PTR P1, ULONG_PTR P2, ULONG_PTR P3, ULONG_PTR P4)
{
    Stops++;
    HOST_CHECK_MSG(FALSE, "%s: stop %#x (%#lx, %lu, %lu, %lu)", Step, Code, (unsigned long)P1, (unsigned long)P2,
                   (unsigned long)P3, (unsigned long)P4);
    ExRaiseStatus(STATUS_INTERNAL_ERROR);
}

static ULONG Entry(ULONG Cluster)
{
    PVOID Fat = Volume + RESERVED * 512;
    return Vcb.AllocationSupport.FatIndexBitSize == 32 ? ((PULONG)Fat)[Cluster] : ((PUSHORT)Fat)[Cluster];
}

static BOOLEAN IsLast(ULONG Value)
{
    return Value == (Vcb.AllocationSupport.FatIndexBitSize == 32 ? FAT_CLUSTER_LAST : (USHORT)FAT_CLUSTER_LAST);
}

static VOID Format(ULONG Bits, ULONG Count)
{
    ULONG SectorsPerFat = ((Count + 2) * (Bits / 8) + 511) / 512, Cluster;

    if (Vcb.Windows)
        FatTearDownAllocationSupport(&Context, &Vcb);
    RtlZeroMemory(&Vcb, sizeof(Vcb));
    RtlZeroMemory(Files, sizeof(Files));
    Clusters = Count;
    Vcb.VirtualVolumeFile = &VolumeFile;
    Vcb.Bpb.BytesPerSector = 512;
    Vcb.Bpb.SectorsPerCluster = 1;
    Vcb.Bpb.ReservedSectors = RESERVED;
    Vcb.Bpb.Fats = 1;
    if (Bits == 32)
        Vcb.Bpb.LargeSectorsPerFat = SectorsPerFat;
    else
        Vcb.Bpb.SectorsPerFat = (USHORT)SectorsPerFat;
    Vcb.Bpb.LargeSectors = RESERVED + SectorsPerFat + Count;
    Vcb.AllocationSupport.FatIndexBitSize = (UCHAR)Bits;
    ExInitializeFastMutex(&Vcb.FreeClusterBitMapMutex);
    ExInitializeResourceLite(&Vcb.ChangeBitMapResource);

    /* All in use, one cluster per chain */
    for (Cluster = 0; Cluster < Count + 2; Cluster++)
    {
        if (Bits == 32)
            ((PULONG)(Volume + RESERVED * 512))[Cluster] = FAT_CLUSTER_LAST;
        else
            ((PUSHORT)(Volume + RESERVED * 512))[Cluster] = (USHORT)FAT_CLUSTER_LAST;
    }
}

static VOID Free(ULONG Cluster, ULONG Count)
{
    for (; Count; Count--, Cluster++)
    {
        if (Vcb.AllocationSupport.FatIndexBitSize == 32)
            ((PULONG)(Volume + RESERVED * 512))[Cluster] = 0;
        else
            ((PUSHORT)(Volume + RESERVED * 512))[Cluster] = 0;
    }
}

/* The FAT, the bitmap of the current window and both counts tell the same */
static ULONG CheckCounts(VOID)
{
    ULONG Cluster, Window, InWindow, Total = 0, Differs = 0;

    for (Window = 0; Window < Vcb.NumberOfWindows; Window++)
    {
        PFAT_WINDOW Part = &Vcb.Windows[Window];
        for (Cluster = Part->FirstCluster, InWindow = 0; Cluster <= Part->LastCluster; Cluster++)
        {
            InWindow += Entry(Cluster) == 0;
            if (Part == Vcb.CurrentWindow &&
                ((Vcb.FreeClusterBitMap.Buffer[(Cluster - Part->FirstCluster) / 32] >>
                  ((Cluster - Part->FirstCluster) % 32)) & 1) != (Entry(Cluster) != 0))
            {
                Differs++;
            }
        }
        HOST_CHECK_MSG(InWindow == Part->ClustersFree, "%s: window %u: %u free, counted %u", Step, Window, InWindow,
                       Part->ClustersFree);
        Total += InWindow;
    }
    HOST_CHECK_MSG(Differs == 0, "%s: %u bits differ from the FAT", Step, Differs);
    HOST_CHECK_MSG(Total == Vcb.AllocationSupport.NumberOfFreeClusters, "%s: %u free on the volume, counted %u", Step,
                   Total, Vcb.AllocationSupport.NumberOfFreeClusters);
    HOST_CHECK_MSG(Pins == 0 && Context.PinCount == 0, "%s: %u pins", Step, Pins);
    HOST_CHECK(Vcb.FreeClusterBitMapMutex.Count == FM_LOCK_BIT);
    HOST_CHECK(!ExIsResourceAcquiredExclusiveLite(&Vcb.ChangeBitMapResource) &&
               !ExIsResourceAcquiredSharedLite(&Vcb.ChangeBitMapResource));
    return Total;
}

static VOID Mount(ULONG Windows)
{
    FatSetupAllocationSupport(&Context, &Vcb);
    HOST_CHECK_MSG(Vcb.AllocationSupport.NumberOfClusters == Clusters && Vcb.NumberOfWindows == Windows,
                   "%s: %u clusters, %u windows", Step, Vcb.AllocationSupport.NumberOfClusters, Vcb.NumberOfWindows);
    CheckCounts();
}

/* The chain in the FAT is the file's map */
static VOID CheckFile(PFILE_MAP File, ULONG Count)
{
    ULONG Run, i, Cluster, Next, Found = 0, Broken = 0;

    for (Run = 0; Run < File->Count; Run++)
    {
        Cluster = FatGetIndexFromLbo(&Vcb, File->Runs[Run].Lbo);
        for (i = 0; i < File->Runs[Run].Size / 512; i++, Cluster++, Found++)
        {
            Next = i + 1 < File->Runs[Run].Size / 512 ? Cluster + 1
                   : Run + 1 < File->Count ? FatGetIndexFromLbo(&Vcb, File->Runs[Run + 1].Lbo) : 0;
            Broken += Next ? Entry(Cluster) != Next : !IsLast(Entry(Cluster));
        }
    }
    HOST_CHECK_MSG(Found == Count && Broken == 0, "%s: %u of %u clusters, %u wrong links", Step, Found, Count, Broken);
}

static NTSTATUS Take(PFILE_MAP File, ULONG Count, ULONG Hint)
{
    volatile NTSTATUS Status = STATUS_SUCCESS;
    volatile ULONG Bytes = Count * 512;

    Context.ExceptionStatus = STATUS_SUCCESS;
    _SEH2_TRY
    {
        FatAllocateDiskSpace(&Context, &Vcb, Hint, (PULONG)&Bytes, FALSE, &File->Mcb);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (NT_SUCCESS(Status))
        CheckFile(File, Count);
    else
        HOST_CHECK(File->Count == 0);
    return Status;
}

static VOID Give(PFILE_MAP File)
{
    FatDeallocateDiskSpace(&Context, &Vcb, &File->Mcb, FALSE);
    File->Count = 0;
}

/* Room enough, but only in pieces, and the piece the search begins with or likes best ends at the window's end */
static VOID TailOfWindow(ULONG Bits, ULONG Count, ULONG Windows, ULONG Window, ULONG Tail, BOOLEAN Hinted)
{
    ULONG First = 2 + Window * MAX_CLUSTER_BITMAP_SIZE, End, i;
    NTSTATUS Status;

    Format(Bits, Count);
    End = Window + 1 < Windows ? First + MAX_CLUSTER_BITMAP_SIZE : Count + 2;
    for (i = 0; i < 5; i++)
        Free(First + 1000 + i * 200, 100);
    Free(End - Tail, Tail);
    Mount(Windows);

    Status = Take(&Files[0], 343, Hinted ? End - Tail : 0);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "%s: status %#x", Step, Status);
    CheckCounts();
    if (Status != STATUS_SUCCESS)
        return;
    HOST_CHECK(Vcb.AllocationSupport.NumberOfFreeClusters == 500 + Tail - 343);

    /* The rest to the last cluster, then nothing more */
    HOST_CHECK(Take(&Files[1], 500 + Tail - 343, 0) == STATUS_SUCCESS);
    HOST_CHECK(CheckCounts() == 0);
    HOST_CHECK(Take(&Files[2], 1, 0) == STATUS_DISK_FULL);
    HOST_CHECK(CheckCounts() == 0);
    Give(&Files[0]);
    HOST_CHECK(CheckCounts() == 343);
    HOST_CHECK(Take(&Files[2], 344, 0) == STATUS_DISK_FULL);
    HOST_CHECK(Take(&Files[2], 343, 0) == STATUS_SUCCESS);
    HOST_CHECK(CheckCounts() == 0);
}

/* With another window behind it, the last run of a window goes on in the next one */
static VOID AcrossWindows(ULONG Count, ULONG Windows, ULONG Tail, BOOLEAN Hinted)
{
    ULONG Border = 2 + MAX_CLUSTER_BITMAP_SIZE, i;
    NTSTATUS Status;

    Format(32, Count);
    for (i = 0; i < 5; i++)
        Free(1000 + i * 200, 100);
    Free(Border - Tail, Tail + 300);
    Mount(Windows);
    HOST_CHECK(Vcb.CurrentWindow == &Vcb.Windows[0]);
    Status = Take(&Files[0], 343, Hinted ? Border - Tail : 0);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS && Files[0].Count == 1 &&
                   FatGetIndexFromLbo(&Vcb, Files[0].Runs[0].Lbo) == Border - Tail,
                   "%s: status %#x, %u runs", Step, Status, Files[0].Count);
    HOST_CHECK(CheckCounts() == 500 + Tail + 300 - 343);
    Give(&Files[0]);
    HOST_CHECK(CheckCounts() == 500 + Tail + 300);
}

static ULONG Seed;

static ULONG Random(ULONG Limit)
{
    Seed = Seed * 1103515245 + 12345;
    return (Seed >> 16) % Limit;
}

/* Files of one size are copied until none fits, some go, and it starts over */
static VOID Fill(ULONG Bits, ULONG Count, ULONG Windows, ULONG FreeClusters, ULONG Size)
{
    ULONG Cluster, Round, i, Left = FreeClusters, Refused = 0;
    NTSTATUS Status;

    Format(Bits, Count);
    while (Left)
    {
        Cluster = 2 + Random(Count);
        for (i = 1 + Random(150); i && Left && Cluster < Count + 2 && Entry(Cluster) != 0; i--, Left--)
            Free(Cluster++, 1);
    }
    Mount(Windows);

    for (Round = 0; Round < 4; Round++)
    {
        for (i = 0; i < FILES; i++)
        {
            if (Files[i].Count)
                continue;
            Left = Vcb.AllocationSupport.NumberOfFreeClusters;
            Status = Take(&Files[i], Size, 0);
            HOST_CHECK_MSG(Status == (Left >= Size ? STATUS_SUCCESS : STATUS_DISK_FULL), "%s: %u free, status %#x",
                           Step, Left, Status);
            if (Status != STATUS_SUCCESS && ++Refused % 20 == 0)
                break;
        }
        CheckCounts();
        for (i = 0; i < FILES; i++)
        {
            if (Files[i].Count && Random(3) == 0)
                Give(&Files[i]);
        }
        CheckCounts();
    }
    HOST_CHECK(Refused >= 80);
    for (i = 0; i < FILES; i++)
    {
        if (Files[i].Count)
            Give(&Files[i]);
    }
    HOST_CHECK(CheckCounts() == FreeClusters);
}

int main(void)
{
    ULONG Turn;

    KeEnterCriticalRegion();
    Step = "FAT32, one window, hint at the last run";
    TailOfWindow(32, 64496, 1, 0, 100, TRUE);
    Step = "FAT32, one window, longest run is the last";
    TailOfWindow(32, 64496, 1, 0, 150, FALSE);
    Step = "FAT32, one full window, hint at the last run";
    TailOfWindow(32, 65536, 1, 0, 100, TRUE);
    Step = "FAT32, two windows, hint at the end of the first";
    TailOfWindow(32, 66512, 2, 0, 100, TRUE);
    Step = "FAT32, two windows, longest run ends the first";
    TailOfWindow(32, 66512, 2, 0, 150, FALSE);
    Step = "FAT32, two windows, hint at the end of the volume";
    TailOfWindow(32, 70000, 2, 1, 100, TRUE);
    Step = "FAT32, two windows, longest run ends the volume";
    TailOfWindow(32, 70000, 2, 1, 150, FALSE);
    Step = "FAT32, two windows, hinted run goes on in the second";
    AcrossWindows(66512, 2, 100, TRUE);
    Step = "FAT32, two windows, longest run goes on in the second";
    AcrossWindows(66512, 2, 150, FALSE);
    Step = "FAT16, hint at the last run";
    TailOfWindow(16, 64496, 1, 0, 100, TRUE);
    Step = "FAT16, longest run is the last";
    TailOfWindow(16, 64496, 1, 0, 150, FALSE);

    for (Turn = 1; Turn <= 3; Turn++)
    {
        Seed = Turn;
        Step = "fill FAT32, one window";
        Fill(32, 64496, 1, 12000, 343);
        Step = "fill FAT32, two windows";
        Fill(32, 66512, 2, 12000, 343);
        Step = "fill FAT32, three windows";
        Fill(32, 140000, 3, 12000, 343);
        Step = "fill FAT16";
        Fill(16, 64496, 1, 12000, 343);
    }
    HOST_CHECK(Stops == 0);
    KeLeaveCriticalRegion();
    return HOST_CHECK_DONE();
}
