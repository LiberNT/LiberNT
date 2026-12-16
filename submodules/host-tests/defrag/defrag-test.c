/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Drive optimization engine on a strict simulated disk and on real NTFS volumes
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdio.h>
#include <unistd.h>

#include "../../../sdk/lib/defrag/engine.c"
#include "volume.h"

static int Failures;

#define CHECK(Condition, ...) \
    do \
    { \
        if (!(Condition)) \
        { \
            printf("%s:%d: ", __FILE__, __LINE__); \
            printf(__VA_ARGS__); \
            printf("\n"); \
            ++Failures; \
        } \
    } while (0)

#define SIM_CLUSTERS 20000
#define SIM_FILES 400
#define SIM_FREE 0xFFFF
#define SIM_PENDING 0xFFFE
#define SIM_FIXED 0xFFFD

/* Owner and Vcn describe what each cluster holds. A released cluster stays unusable until the bitmap is read again. */
typedef struct _SIM_DISK
{
    uint16_t Owner[SIM_CLUSTERS];
    uint32_t Vcn[SIM_CLUSTERS];
    ULONG Size[SIM_FILES];
    BOOL Locked[SIM_FILES];
    ULONG Moves;
    ULONG FailEvery;
    ULONG CancelAfter;
    LONG Opened;
} SIM_DISK;

static uint64_t Seed;

static ULONG
Random(ULONG Limit)
{
    Seed = Seed * 6364136223846793005ULL + 1442695040888963407ULL;
    return (ULONG)((Seed >> 33) % Limit);
}

static DWORD
SimQueryGeometry(PVOID Context, PDEFRAG_GEOMETRY Geometry)
{
    (void)Context;
    memset(Geometry, 0, sizeof(*Geometry));
    Geometry->TotalClusters = SIM_CLUSTERS;
    Geometry->BytesPerCluster = 4096;
    return ERROR_SUCCESS;
}

static DWORD
SimReadBitmap(PVOID Context, PUCHAR *Bitmap, PULONGLONG Clusters)
{
    SIM_DISK *Disk = Context;
    ULONG Index;

    *Bitmap = calloc(1, SIM_CLUSTERS / 8 + 1);
    *Clusters = SIM_CLUSTERS;
    for (Index = 0; Index < SIM_CLUSTERS; ++Index)
    {
        if (Disk->Owner[Index] == SIM_PENDING)
            Disk->Owner[Index] = SIM_FREE;
        if (Disk->Owner[Index] != SIM_FREE)
            (*Bitmap)[Index / 8] |= 1 << (Index % 8);
    }
    return ERROR_SUCCESS;
}

static DWORD
SimEnumerate(PVOID Context, PDEFRAG_STREAM_CALLBACK Callback, PVOID CallbackContext)
{
    SIM_DISK *Disk = Context;
    WCHAR Path[2] = { 0 };
    ULONG Index;

    for (Index = 0; Index < SIM_FILES; ++Index)
    {
        Path[0] = (WCHAR)(Index + 1);
        if (!Callback(CallbackContext, Path, Disk->Locked[Index] ? DEFRAG_STREAM_UNMOVABLE : 0))
            break;
    }
    return ERROR_SUCCESS;
}

static DWORD
SimOpen(PVOID Context, PCWSTR Path, PVOID *Stream)
{
    ++((SIM_DISK *)Context)->Opened;
    *Stream = (PVOID)(size_t)Path[0];
    return ERROR_SUCCESS;
}

static VOID
SimClose(PVOID Context, PVOID Stream)
{
    (void)Stream;
    --((SIM_DISK *)Context)->Opened;
}

static DWORD
SimGetExtents(PVOID Context, PVOID Stream, PDEFRAG_EXTENT *Extents, PULONG Count)
{
    SIM_DISK *Disk = Context;
    ULONG File = (ULONG)(size_t)Stream - 1, Vcn;
    static ULONG Lcns[SIM_CLUSTERS];

    for (Vcn = 0; Vcn < SIM_CLUSTERS; ++Vcn)
    {
        if (Disk->Owner[Vcn] == File)
            Lcns[Disk->Vcn[Vcn]] = Vcn;
    }
    *Count = 0;
    *Extents = malloc((Disk->Size[File] + 1) * sizeof(**Extents));
    for (Vcn = 0; Vcn < Disk->Size[File]; ++Vcn)
    {
        if (Vcn && Lcns[Vcn] == Lcns[Vcn - 1] + 1)
        {
            ++(*Extents)[*Count - 1].Count;
            continue;
        }
        (*Extents)[*Count].Vcn = Vcn;
        (*Extents)[*Count].Lcn = Lcns[Vcn];
        (*Extents)[(*Count)++].Count = 1;
    }
    return ERROR_SUCCESS;
}

static DWORD
SimMove(PVOID Context, PVOID Stream, ULONGLONG Vcn, ULONGLONG Lcn, ULONG Count)
{
    SIM_DISK *Disk = Context;
    ULONG File = (ULONG)(size_t)Stream - 1, Index, Cluster;

    if (Disk->FailEvery && !(++Disk->Moves % Disk->FailEvery))
        return ERROR_ACCESS_DENIED;
    CHECK(Count && Vcn + Count <= Disk->Size[File], "move outside file %u", File);
    CHECK(!Disk->Locked[File], "locked file %u moved", File);
    CHECK(Lcn + Count <= SIM_CLUSTERS, "move past the end of the disk");
    for (Index = 0; Index < Count; ++Index)
    {
        if (Disk->Owner[Lcn + Index] != SIM_FREE)
        {
            CHECK(FALSE, "cluster %llu is not free", (unsigned long long)(Lcn + Index));
            return ERROR_ACCESS_DENIED;
        }
    }
    for (Cluster = 0; Cluster < SIM_CLUSTERS; ++Cluster)
    {
        if (Disk->Owner[Cluster] == File && Disk->Vcn[Cluster] >= Vcn && Disk->Vcn[Cluster] < Vcn + Count)
            Disk->Owner[Cluster] = SIM_PENDING;
    }
    for (Index = 0; Index < Count; ++Index)
    {
        Disk->Owner[Lcn + Index] = (uint16_t)File;
        Disk->Vcn[Lcn + Index] = (uint32_t)Vcn + Index;
    }
    return ERROR_SUCCESS;
}

static BOOL
SimProgress(PVOID Context, DEFRAG_PHASE Phase, ULONG Percent)
{
    SIM_DISK *Disk = Context;

    CHECK(Percent <= 100 && Phase <= DefragPhaseConsolidate, "progress %u", Percent);
    return !Disk->CancelAfter || --Disk->CancelAfter;
}

static VOID
SimBuild(SIM_DISK *Disk, ULONG FillPercent, BOOL Locks)
{
    ULONG File, Used = 0, Vcn, Cluster, Run;

    memset(Disk, 0, sizeof(*Disk));
    for (Cluster = 0; Cluster < SIM_CLUSTERS; ++Cluster)
        Disk->Owner[Cluster] = SIM_FREE;
    for (Cluster = 8000; Cluster < 8200; ++Cluster)
        Disk->Owner[Cluster] = SIM_FIXED;
    for (File = 0; File < SIM_FILES; ++File)
    {
        Disk->Size[File] = Random(8) ? Random(60) : Random(400);
        Disk->Locked[File] = Locks && !Random(40);
        if ((Used + Disk->Size[File] + 200) * 100 > SIM_CLUSTERS * FillPercent)
            Disk->Size[File] = 0;
        Used += Disk->Size[File];
        for (Vcn = 0; Vcn < Disk->Size[File];)
        {
            Cluster = Random(SIM_CLUSTERS);
            for (Run = 1 + Random(20); Run && Vcn < Disk->Size[File] && Cluster < SIM_CLUSTERS; --Run, ++Cluster)
            {
                if (Disk->Owner[Cluster] != SIM_FREE)
                    break;
                Disk->Owner[Cluster] = (uint16_t)File;
                Disk->Vcn[Cluster] = Vcn++;
            }
        }
    }
}

static VOID
SimVerify(SIM_DISK *Disk, const char *Name)
{
    static UCHAR Seen[SIM_CLUSTERS];
    ULONG File, Cluster, Count;

    for (File = 0; File < SIM_FILES; ++File)
    {
        memset(Seen, 0, sizeof(Seen));
        for (Cluster = Count = 0; Cluster < SIM_CLUSTERS; ++Cluster)
        {
            if (Disk->Owner[Cluster] != File)
                continue;
            CHECK(Disk->Vcn[Cluster] < Disk->Size[File] && !Seen[Disk->Vcn[Cluster]], "%s: file %u corrupt", Name, File);
            Seen[Disk->Vcn[Cluster]] = 1;
            ++Count;
        }
        CHECK(Count == Disk->Size[File], "%s: file %u has %u of %u clusters", Name, File, Count, Disk->Size[File]);
    }
    for (Cluster = 8000; Cluster < 8200; ++Cluster)
        CHECK(Disk->Owner[Cluster] == SIM_FIXED, "%s: fixed cluster %u changed", Name, Cluster);
    CHECK(!Disk->Opened, "%s: %d streams left open", Name, Disk->Opened);
}

static VOID
TestSimulated(VOID)
{
    static const ULONG Fills[] = { 5, 30, 60, 80, 90, 97 };
    static SIM_DISK Disk;
    DEFRAG_BACKEND Backend = { &Disk, SimQueryGeometry, SimReadBitmap, SimEnumerate, SimOpen,
                               SimGetExtents, SimMove, SimClose, SimProgress };
    DEFRAG_STATISTICS Before, After, Packed;
    ULONG Round, Fill;
    BOOL Locks, Disturbed;
    DWORD Error;

    for (Round = 0; Round < 120; ++Round)
    {
        Seed = Round + 1;
        Fill = Fills[Round % ARRAYSIZE(Fills)];
        Locks = Round / 6 % 2;
        Disturbed = Round % 5 == 1 || Round % 5 == 2;
        SimBuild(&Disk, Fill, Locks);
        CHECK(!DefragAnalyze(&Backend, &Before), "analysis failed");
        CHECK(Before.Streams == SIM_FILES && Before.Movable + Before.Unmovable == SIM_FILES, "stream count");
        CHECK(Before.FreeClusters + Before.UsedClusters == SIM_CLUSTERS, "cluster count");

        if (Round % 5 == 1)
            Disk.FailEvery = 3;
        if (Round % 5 == 2)
            Disk.CancelAfter = SIM_FILES + 1 + Random(3000);
        Error = DefragDefragment(&Backend);
        CHECK(!Error || (Round % 5 == 2 && Error == ERROR_CANCELLED), "defragmentation returned %u", Error);
        SimVerify(&Disk, "defragment");
        Disk.FailEvery = Disk.CancelAfter = 0;
        CHECK(!DefragAnalyze(&Backend, &After), "analysis failed");
        CHECK(After.UsedClusters == Before.UsedClusters, "used clusters changed");
        if (!Disturbed)
            CHECK(After.FileFragments <= Before.FileFragments, "fill %u: fragments %llu to %llu", Fill,
                  (unsigned long long)Before.FileFragments, (unsigned long long)After.FileFragments);
        if (!Disturbed && !Locks)
            CHECK(!After.FragmentedFiles, "fill %u: %llu files left fragmented", Fill,
                  (unsigned long long)After.FragmentedFiles);

        CHECK(!DefragConsolidate(&Backend), "consolidation failed");
        SimVerify(&Disk, "consolidate");
        CHECK(!DefragAnalyze(&Backend, &Packed), "analysis failed");
        CHECK(Packed.FileFragments <= After.FileFragments, "fill %u: consolidation left %llu fragments of %llu", Fill,
              (unsigned long long)Packed.FileFragments, (unsigned long long)After.FileFragments);
        if (!Locks && Fill < 97)
            CHECK(Packed.LargestFree * 10 >= Packed.FreeClusters * 5, "fill %u: largest free region %llu of %llu", Fill,
                  (unsigned long long)Packed.LargestFree, (unsigned long long)Packed.FreeClusters);
        if (Round < 12)
            printf("simulated %2u%% full%s: fragments %llu -> %llu, largest free %llu -> %llu -> %llu of %llu\n", Fill,
                   Locks ? ", locked files" : "", (unsigned long long)Before.FileFragments,
                   (unsigned long long)After.FileFragments, (unsigned long long)Before.LargestFree,
                   (unsigned long long)After.LargestFree, (unsigned long long)Packed.LargestFree,
                   (unsigned long long)Packed.FreeClusters);
    }
}

static VOID
TestMeasure(VOID)
{
    const DEFRAG_EXTENT Joined[] = { { 0, 100, 5 }, { 5, 105, 5 }, { 16, 110, 4 } };
    const DEFRAG_EXTENT Split[] = { { 0, 100, 5 }, { 5, 200, 5 }, { 10, 50, 4 } };
    const DEFRAG_EXTENT Large[] = { { 0, 0, 20000 }, { 20000, 40000, 20000 } };
    DEFRAG_LAYOUT Layout;
    ULONG First;

    DefragMeasure(Joined, 3, 16384, &Layout);
    CHECK(Layout.Runs == 1 && !Layout.Fragments && Layout.Clusters == 14, "joined extents");
    DefragMeasure(Split, 3, 16384, &Layout);
    CHECK(Layout.Runs == 3 && Layout.Fragments == 2 && Layout.LowestLcn == 50 && Layout.HighestLcn == 205, "split extents");
    DefragMeasure(Large, 2, 16384, &Layout);
    CHECK(Layout.Runs == 2 && !Layout.Fragments, "large fragments count");
    DefragMeasure(NULL, 0, 16384, &Layout);
    CHECK(!Layout.Runs && !Layout.Clusters, "empty stream");
    CHECK(DefragPickWindow(Split, 3, 9, &First) == 2 && First == 1, "window");
    CHECK(!DefragPickWindow(Split, 3, 5, &First), "window without gain");
}

#define FILE_COUNT 600
#define BLOCK 65536

static ULONG Sizes[FILE_COUNT];
static ULONG Kinds[FILE_COUNT];

static VOID
MakePath(PWSTR Path, ULONG Index)
{
    static const char Digits[] = "0123456789";
    const char *Prefix = Index % 3 ? "\\f" : "\\dir\\f";
    ULONG Length = 0;

    while (Prefix[Length])
    {
        Path[Length] = (WCHAR)Prefix[Length];
        ++Length;
    }
    Path[Length++] = (WCHAR)Digits[Index / 100 % 10];
    Path[Length++] = (WCHAR)Digits[Index / 10 % 10];
    Path[Length++] = (WCHAR)Digits[Index % 10];
    Path[Length] = 0;
}

static VOID
FillBlock(UCHAR *Block, ULONG File, ULONG Number)
{
    ULONG Index;

    for (Index = 0; Index < BLOCK; ++Index)
        Block[Index] = (UCHAR)(Kinds[File] == VOLUME_COMPRESSED ? File + Number + Index / 512
                                                               : (Index * 31 + File * 7 + Number * 13) ^ (Index >> 8));
}

static VOID
VerifyFiles(const char *Name)
{
    static UCHAR Expected[BLOCK], Actual[BLOCK];
    WCHAR Path[16];
    ULONG File, Number;

    for (File = 0; File < FILE_COUNT; ++File)
    {
        MakePath(Path, File);
        for (Number = 0; Number < Sizes[File]; ++Number)
        {
            if (Kinds[File] == VOLUME_SPARSE && Number % 2)
                memset(Expected, 0, BLOCK);
            else
                FillBlock(Expected, File, Number);
            if (!VolumeRead(Path, (ULONGLONG)Number * BLOCK, Actual, BLOCK) || memcmp(Expected, Actual, BLOCK))
            {
                CHECK(FALSE, "%s: file %u block %u differs", Name, File, Number);
                return;
            }
        }
    }
    CHECK(!VolumeCheckErrors(), "%s: volume check found errors", Name);
}

static VOID
Scatter(const DEFRAG_BACKEND *Backend)
{
    PDEFRAG_EXTENT Extents;
    DEFRAG_FREE_MAP Map;
    ULONG File, Count, Round, Part, Index;
    WCHAR Path[16];
    size_t Gap;
    PVOID Stream;

    for (Round = 0; Round < 3; ++Round)
    {
        CHECK(!DefragLoadFreeMap(Backend, &Map), "free map");
        for (File = 0; File < FILE_COUNT; ++File)
        {
            if (!Sizes[File])
                continue;
            MakePath(Path, File);
            CHECK(!Backend->Open(Backend->Context, Path, &Stream), "open %u", File);
            CHECK(!Backend->GetExtents(Backend->Context, Stream, &Extents, &Count), "extents %u", File);
            for (Index = 0; Index < Count; Index += 1 + Random(3))
            {
                Gap = Random((ULONG)Map.GapCount);
                Part = (ULONG)min(min(Extents[Index].Count, Map.Gaps[Gap].Count), 16);
                if (Part && !Backend->Move(Backend->Context, Stream, Extents[Index].Vcn, Map.Gaps[Gap].Start, Part))
                {
                    Map.Gaps[Gap].Start += Part + 1;
                    Map.Gaps[Gap].Count -= min(Map.Gaps[Gap].Count, Part + 1);
                }
            }
            free(Extents);
            Backend->Close(Backend->Context, Stream);
        }
        DefragFreeMap(&Map);
    }
}

static VOID
TestVolume(const char *Image, ULONG SectorsPerCluster, ULONG FillPercent)
{
    static UCHAR Block[BLOCK];
    const ULONG ImageMegabytes = 128, Sectors = ImageMegabytes * 1024 * 2, Blocks = Sectors / (BLOCK / 512);
    DEFRAG_STATISTICS Before, After, Packed;
    DEFRAG_BACKEND Backend;
    WCHAR Path[16], Directory[] = { '\\', 'd', 'i', 'r', 0 };
    ULONG File, Round, Written = 0;

    Seed = SectorsPerCluster + FillPercent;
    memset(Sizes, 0, sizeof(Sizes));
    if (!VolumeReserve(Image, Sectors))
    {
        CHECK(FALSE, "no room for the %u MB image %s", ImageMegabytes, Image);
        return;
    }
    CHECK(VolumeFormat(Image, Sectors, SectorsPerCluster), "format");
    CHECK(VolumeOpen(Image, &Backend), "open");
    CHECK(VolumeCreate(Directory, TRUE, 0), "directory");
    for (File = 0; File < FILE_COUNT; ++File)
    {
        Kinds[File] = File % 25 == 7 && SectorsPerCluster <= 8 ? VOLUME_COMPRESSED : File % 25 == 11 ? VOLUME_SPARSE : 0;
        MakePath(Path, File);
        CHECK(VolumeCreate(Path, FALSE, Kinds[File]), "create %u", File);
    }
    for (Round = 0; Written * 100 < Blocks * FillPercent && Round < 100000; ++Round)
    {
        File = Random(Random(3) ? FILE_COUNT : 40);
        if (Kinds[File] == VOLUME_SPARSE && Sizes[File] % 2)
            ++Sizes[File];
        FillBlock(Block, File, Sizes[File]);
        MakePath(Path, File);
        if (!VolumeWrite(Path, (ULONGLONG)Sizes[File] * BLOCK, Block, BLOCK))
            break;
        ++Sizes[File];
        ++Written;
    }
    for (File = 0; File < FILE_COUNT; File += 4)
    {
        MakePath(Path, File);
        CHECK(VolumeDelete(Path), "delete %u", File);
        Sizes[File] = 0;
    }
    Scatter(&Backend);
    VerifyFiles("before");
    CHECK(!DefragAnalyze(&Backend, &Before), "analysis");
    CHECK(Before.FileFragments > 200, "only %llu fragments before", (unsigned long long)Before.FileFragments);
    CHECK(!DefragDefragment(&Backend), "defragmentation");
    VerifyFiles("defragmented");
    CHECK(!DefragAnalyze(&Backend, &After), "analysis");
    CHECK(After.FragmentedFiles == 0 && After.FragmentedPercent == 0, "%llu files still fragmented",
          (unsigned long long)After.FragmentedFiles);
    CHECK(!DefragConsolidate(&Backend), "consolidation");
    VerifyFiles("consolidated");
    CHECK(!DefragAnalyze(&Backend, &Packed), "analysis");
    CHECK(Packed.LargestFree >= After.LargestFree && !Packed.FragmentedFiles, "consolidation");
    VolumeClose();
    CHECK(VolumeOpen(Image, &Backend), "open again");
    VerifyFiles("remounted");
    VolumeClose();
    printf("NTFS %2u sectors/cluster, %u%% written: %llu%% fragmented (%llu fragments) -> %u%% (%llu), "
           "largest free %llu -> %llu -> %llu clusters\n", SectorsPerCluster, FillPercent,
           (unsigned long long)Before.FragmentedPercent, (unsigned long long)Before.FileFragments, After.FragmentedPercent,
           (unsigned long long)After.FileFragments, (unsigned long long)Before.LargestFree,
           (unsigned long long)After.LargestFree, (unsigned long long)Packed.LargestFree);
}

int
main(int Count, char **Arguments)
{
    char Image[] = "defrag-test.XXXXXX";
    int Descriptor = Count > 1 ? -1 : mkstemp(Image);
    const char *Path = Count > 1 ? Arguments[1] : Image;

    TestMeasure();
    TestSimulated();
    TestVolume(Path, 1, 60);
    TestVolume(Path, 16, 70);
    TestVolume(Path, 8, 85);
    if (Descriptor >= 0)
    {
        close(Descriptor);
        unlink(Image);
    }
    printf("%d failures\n", Failures);
    return Failures != 0;
}
