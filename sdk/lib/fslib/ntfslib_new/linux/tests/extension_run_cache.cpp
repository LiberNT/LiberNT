/*
 * PROJECT:     LiberNT NTFS tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Verify that resizing a stream kept in an extension record leaves no old cluster list behind
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>
#include <fcntl.h>
#include <sys/wait.h>
#include <unistd.h>
#include <ntfs_linux.h>
#include <ntfsformat.h>
#include <ntfslib_new_internal.h>

static const ULONG SectorBytes = 512, ClusterBytes = 4096;
static const ULONGLONG TotalSectors = 131072;
static std::string Path;
static PVolume Volume;

static NTSTATUS ImageWrite(_In_ PVOID Context, _In_ ULONGLONG Offset, _In_ ULONG Length, _In_ const void* Buffer)
{
    return pwrite(*static_cast<int*>(Context), Buffer, Length, static_cast<off_t>(Offset)) == static_cast<ssize_t>(Length)
        ? STATUS_SUCCESS
        : STATUS_END_OF_FILE;
}

static PVOID ImageAlloc(_In_ PVOID Context, _In_ ULONG Length)
{
    (void)Context;
    return malloc(Length);
}

static void ImageFree(_In_ PVOID Context, _In_ PVOID Buffer)
{
    (void)Context;
    free(Buffer);
}

static bool Format(_In_ int Fd)
{
    NtfsFormatParameters Params;

    std::memset(&Params, 0, sizeof(Params));
    Params.TotalSectors = TotalSectors;
    Params.BytesPerSector = SectorBytes;
    Params.SectorsPerCluster = ClusterBytes / SectorBytes;
    Params.MediaDescriptor = 0xF8;
    Params.QuickFormat = TRUE;
    Params.IoContext = &Fd;
    Params.Write = ImageWrite;
    Params.Allocate = ImageAlloc;
    Params.Free = ImageFree;
    return NT_SUCCESS(NtfsVolumeFormat(&Params));
}

static void Require(_In_ bool Condition, _In_ const char* What)
{
    if (!Condition)
    {
        printf("could not prepare the volume: %s\n", What);
        fflush(stdout);
        _exit(2);
    }
}

static void Mount()
{
    PNtfsVolume Opened = NULL;

    Require(NT_SUCCESS(NtfsDiskInitializeLinuxWritable(Path.c_str(), nullptr)), "open image");
    NtfsSetReadOnlyMode(FALSE);
    Require(NT_SUCCESS(NtfsProbePartitionAndOpenVolume(SectorBytes, &Opened)), "mount");
    Volume = reinterpret_cast<PVolume>(Opened);
}

static PNtfsFileRecord Create(_In_ const char* Text)
{
    WCHAR Name[32];
    ULONG Length;
    PNtfsFileRecord File = NULL;

    for (Length = 0; Text[Length]; Length++)
        Name[Length] = static_cast<WCHAR>(Text[Length]);
    Name[Length] = 0;
    Require(NT_SUCCESS(NtfsMasterFileTableCreateFile(reinterpret_cast<PNtfsMasterFileTable>(Volume->MFT), Name, Length,
                                                     FALSE, 0, &File)), "create file");
    return File;
}

static NTSTATUS Write(_In_ PNtfsFileRecord File, _In_ ULONGLONG Cluster, _In_ ULONG Count, _In_ UCHAR Value)
{
    std::vector<UCHAR> Data(Count * ClusterBytes, Value);
    ULONG Length = static_cast<ULONG>(Data.size());
    LARGE_INTEGER Offset;

    Offset.QuadPart = Cluster * ClusterBytes;
    return NtfsFileRecordWriteFileData(File, TypeData, NULL, Data.data(), &Length, &Offset);
}

static bool Holds(_In_ PNtfsFileRecord File, _In_ ULONGLONG Cluster, _In_ ULONG Count, _In_ UCHAR Value, _In_ const char* What)
{
    std::vector<UCHAR> Data(Count * ClusterBytes, static_cast<UCHAR>(~Value));
    ULONG Length = static_cast<ULONG>(Data.size());
    NTSTATUS Status = NtfsFileRecordCopyData(File, TypeData, NULL, Data.data(), &Length, Cluster * ClusterBytes);

    if (!NT_SUCCESS(Status))
    {
        printf("  %s: read failed with 0x%08x\n", What, (unsigned)Status);
        return false;
    }
    for (size_t Index = 0; Index < Data.size(); Index++)
    {
        if (Data[Index] != Value)
        {
            printf("  %s: byte %zu is 0x%02x, expected 0x%02x\n", What, Index, Data[Index], Value);
            return false;
        }
    }
    return true;
}

static bool Succeeded(_In_ NTSTATUS Status, _In_ const char* What)
{
    if (!NT_SUCCESS(Status))
        printf("  %s: failed with 0x%08x\n", What, (unsigned)Status);
    return NT_SUCCESS(Status);
}

static ULONG AllocatedClusters(_In_ PNtfsFileRecord File)
{
    return static_cast<ULONG>(NtfsFileRecordGetAttribute(File, TypeData, NULL)->NonResident.AllocatedSize / ClusterBytes);
}

/* Two files that grow in turns. The first one ends up with a cluster list that only fits an extension record. */
static ULONG Fragment(_In_ PNtfsFileRecord File, _In_ PNtfsFileRecord Neighbour)
{
    PFileRecord Record = reinterpret_cast<PFileRecord>(File);
    ULONG Clusters;

    for (Clusters = 0; Clusters < 400; Clusters++)
    {
        PUCHAR Attribute = reinterpret_cast<PUCHAR>(NtfsFileRecordGetAttribute(File, TypeData, NULL));

        if (Attribute && (Attribute < Record->Data || Attribute >= Record->Data + Record->Header->AllocatedSize))
            break;
        /* Appending reserves space ahead, setting the size takes just the one cluster */
        for (PNtfsFileRecord Next : { File, Neighbour })
        {
            Require(NT_SUCCESS(NtfsFileRecordSetFileDataSize(Next, TypeData, NULL, (Clusters + 1) * ClusterBytes)) &&
                    NT_SUCCESS(Write(Next, Clusters, 1, Next == File ? 0xA1 : 0xB2)), "append");
        }
    }
    Require(Clusters < 400, "move the stream into an extension record");
    return Clusters;
}

static bool GrowAllocation(_In_ PNtfsFileRecord File, _In_ ULONG Clusters)
{
    if (!Holds(File, 0, Clusters, 0xA1, "read before growing") ||
        !Succeeded(NtfsFileRecordSetFileAllocationSize(File, TypeData, NULL, (Clusters + 8) * ClusterBytes), "grow allocation") ||
        !Succeeded(Write(File, Clusters, 8, 0xC3), "write to the new clusters"))
    {
        return false;
    }
    return Holds(File, 0, Clusters, 0xA1, "old part") && Holds(File, Clusters, 8, 0xC3, "new part");
}

static bool GrowSize(_In_ PNtfsFileRecord File, _In_ ULONG Clusters)
{
    if (!Holds(File, 0, Clusters, 0xA1, "read before growing") ||
        !Succeeded(NtfsFileRecordSetFileDataSize(File, TypeData, NULL, (Clusters + 8) * ClusterBytes), "grow size"))
    {
        return false;
    }
    return Succeeded(Write(File, Clusters, 8, 0xC3), "write to the new clusters") &&
           Holds(File, 0, Clusters, 0xA1, "old part") && Holds(File, Clusters, 8, 0xC3, "new part");
}

/* The clusters a shrink gives back go to another file. Growing again must not write to that file. */
static bool ReuseClusters(_In_ PNtfsFileRecord File, _In_ ULONG Clusters)
{
    static const ULONG Released = 8;
    NtfsRetrievalExtent Extents[8];
    ULONGLONG Start, Old[8], Current;
    ULONG Count = 8, Index, Taken = 0;
    PNtfsFileRecord Other[64] = {};
    bool Good = true;

    if (!Holds(File, 0, Clusters, 0xA1, "read before shrinking"))
        return false;
    for (Index = 0; Index < Released; Index++)
    {
        Count = 1;
        NtfsFileRecordQueryRetrievalPointers(File, TypeData, NULL, Clusters - Released + Index, &Start, Extents, &Count);
        Old[Index] = Extents[0].Lcn;
    }
    if (!Succeeded(NtfsFileRecordSetFileDataSize(File, TypeData, NULL, (Clusters - Released) * ClusterBytes), "shrink"))
        return false;
    Require(AllocatedClusters(File) == Clusters - Released, "release clusters");
    for (Index = 0; Index < 64 && Taken < Released; Index++)
    {
        char Name[16];

        snprintf(Name, sizeof(Name), "\\o%02u", (unsigned)Index);
        Other[Index] = Create(Name);
        Require(NT_SUCCESS(NtfsFileRecordSetFileDataSize(Other[Index], TypeData, NULL, ClusterBytes)) &&
                NT_SUCCESS(Write(Other[Index], 0, 1, 0xD4)), "fill another file");
        Count = 1;
        Current = 0;
        if (NT_SUCCESS(NtfsFileRecordQueryRetrievalPointers(Other[Index], TypeData, NULL, 0, &Start, Extents, &Count)) && Count)
            Current = Extents[0].Lcn;
        for (ULONG Slot = 0; Slot < Released; Slot++)
            Taken += Current == Old[Slot];
    }
    printf("  %u of %u released clusters went to other files\n", (unsigned)Taken, (unsigned)Released);
    if (Succeeded(NtfsFileRecordSetFileAllocationSize(File, TypeData, NULL, Clusters * ClusterBytes), "grow again"))
    {
        Good = Succeeded(Write(File, Clusters - Released, Released, 0xC3), "write after growing again") &&
               Holds(File, Clusters - Released, Released, 0xC3, "rewritten part");
    }
    else
    {
        Good = false;
    }
    for (Index = 0; Index < 64 && Other[Index]; Index++)
        Good = Holds(Other[Index], 0, 1, 0xD4, "another file") && Good;
    return Good;
}

struct ResizeCase
{
    const char* Name;
    bool (*Test)(PNtfsFileRecord File, ULONG Clusters);
};

int main()
{
    static const ResizeCase Cases[] =
    {
        { "growing the allocation", GrowAllocation },
        { "growing the size", GrowSize },
        { "clusters reused after a shrink", ReuseClusters },
    };
    int Failures = 0;

    for (const ResizeCase& Case : Cases)
    {
        char Template[] = "/tmp/ntfslib-extruns.XXXXXX";
        int Result = 0, Fd = mkstemp(Template);
        pid_t Child;

        if (Fd < 0)
            return 1;
        Path = Template;
        if (ftruncate(Fd, static_cast<off_t>(TotalSectors * SectorBytes)) != 0 || !Format(Fd))
            return 1;
        close(Fd);
        fflush(stdout);
        Child = fork();
        if (Child == 0)
        {
            bool Good;

            Mount();
            PNtfsFileRecord File = Create("\\fragmented"), Neighbour = Create("\\neighbour");
            ULONG Clusters = Fragment(File, Neighbour);

            Good = Case.Test(File, Clusters);
            printf("%s %s (%u clusters)\n", Good ? "ok  " : "FAIL", Case.Name, (unsigned)Clusters);
            fflush(stdout);
            _exit(Good ? 0 : 1);
        }
        if (Child < 0 || waitpid(Child, &Result, 0) != Child)
            return 1;
        if (WIFSIGNALED(Result))
            printf("FAIL %s: stopped by signal %d\n", Case.Name, WTERMSIG(Result));
        Failures += Result != 0;
        unlink(Template);
    }
    printf("%d cases, %d failures\n", (int)(sizeof(Cases) / sizeof(Cases[0])), Failures);
    return Failures != 0;
}
