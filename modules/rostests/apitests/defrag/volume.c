/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test how the drive optimization library reads a volume in parts
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <winioctl.h>

static BOOL WINAPI AnswerControl(HANDLE Handle, DWORD Code, PVOID Input, DWORD InputSize, PVOID Output, DWORD OutputSize,
                                 PDWORD Returned, LPOVERLAPPED Overlapped);

#define DeviceIoControl AnswerControl
#include "../../../../sdk/lib/defrag/volume.c"
#undef DeviceIoControl

#define PART_EXTENTS 3
#define BITMAP_CLUSTERS 2000
#define BITMAP_PART 100

static const DEFRAG_EXTENT Stream[] =
{
    { 0, 100, 4 }, { 4, DEFRAG_NO_CLUSTER, 12 }, { 16, 104, 4 }, { 20, 50, 1 }, { 21, 900, 7 }, { 28, 10, 2 }, { 30, 60, 5 }
};
static DWORD FailCode;
static ULONG FailCall;
static ULONG Calls;
static BOOL Stuck;
static MOVE_FILE_DATA Moved;
static UCHAR Disk[BITMAP_CLUSTERS / 8];

static DWORD
AnswerExtents(const STARTING_VCN_INPUT_BUFFER *Input, PRETRIEVAL_POINTERS_BUFFER Output, PDWORD Returned)
{
    ULONG First = 0, Index;

    if (!Stuck)
    {
        while (First < ARRAYSIZE(Stream) && Stream[First].Vcn + Stream[First].Count <= (ULONGLONG)Input->StartingVcn.QuadPart)
            ++First;
    }
    if (First == ARRAYSIZE(Stream))
        return ERROR_HANDLE_EOF;
    Output->StartingVcn.QuadPart = Stream[First].Vcn;
    Output->ExtentCount = min(ARRAYSIZE(Stream) - First, PART_EXTENTS);
    for (Index = 0; Index < Output->ExtentCount; ++Index)
    {
        Output->Extents[Index].NextVcn.QuadPart = Stream[First + Index].Vcn + Stream[First + Index].Count;
        Output->Extents[Index].Lcn.QuadPart = Stream[First + Index].Lcn;
    }
    *Returned = FIELD_OFFSET(RETRIEVAL_POINTERS_BUFFER, Extents) + Output->ExtentCount * sizeof(Output->Extents[0]);
    return First + Output->ExtentCount < ARRAYSIZE(Stream) ? ERROR_MORE_DATA : ERROR_SUCCESS;
}

static DWORD
AnswerBitmap(const STARTING_LCN_INPUT_BUFFER *Input, PVOLUME_BITMAP_BUFFER Output, PDWORD Returned)
{
    ULONG First = Stuck ? 0 : (ULONG)Input->StartingLcn.QuadPart / 8, Bytes = min(sizeof(Disk) - First, BITMAP_PART);

    ok(!(Input->StartingLcn.QuadPart % 8), "asked from cluster %I64d\n", Input->StartingLcn.QuadPart);
    Output->StartingLcn.QuadPart = First * 8;
    Output->BitmapSize.QuadPart = BITMAP_CLUSTERS - First * 8;
    if (Stuck && Calls > 1)
        Bytes = 0;
    memcpy(Output->Buffer, Disk + First, Bytes);
    *Returned = FIELD_OFFSET(VOLUME_BITMAP_BUFFER, Buffer) + Bytes;
    return Stuck || First + Bytes < sizeof(Disk) ? ERROR_MORE_DATA : ERROR_SUCCESS;
}

static BOOL WINAPI
AnswerControl(HANDLE Handle, DWORD Code, PVOID Input, DWORD InputSize, PVOID Output, DWORD OutputSize, PDWORD Returned,
              LPOVERLAPPED Overlapped)
{
    PNTFS_VOLUME_DATA_BUFFER Data = Output;
    DWORD Error = ERROR_INVALID_FUNCTION;

    *Returned = 0;
    if (++Calls == FailCall)
    {
        Error = FailCode;
    }
    else if (Code == FSCTL_GET_RETRIEVAL_POINTERS)
    {
        Error = AnswerExtents(Input, Output, Returned);
    }
    else if (Code == FSCTL_GET_VOLUME_BITMAP)
    {
        Error = AnswerBitmap(Input, Output, Returned);
    }
    else if (Code == FSCTL_MOVE_FILE)
    {
        Moved = *(const MOVE_FILE_DATA *)Input;
        Error = ERROR_SUCCESS;
    }
    else if (Code == FSCTL_GET_NTFS_VOLUME_DATA)
    {
        memset(Data, 0, sizeof(*Data));
        Data->TotalClusters.QuadPart = 5000;
        Data->BytesPerCluster = 4096;
        Data->BytesPerFileRecordSegment = 1024;
        Data->MftValidDataLength.QuadPart = 101 * 1024;
        Error = ERROR_SUCCESS;
    }
    if (Error != ERROR_SUCCESS)
        SetLastError(Error);
    return Error == ERROR_SUCCESS;
}

static VOID
ResetControl(ULONG Call, DWORD Code)
{
    FailCall = Call;
    FailCode = Code;
    Calls = 0;
    Stuck = FALSE;
}

static VOID
TestExtents(VOID)
{
    PDEFRAG_EXTENT Extents;
    ULONG Count, Index, Source;
    DWORD Error;

    ResetControl(0, 0);
    Error = DefragReadExtents(NULL, &Extents, &Count);
    ok(Error == ERROR_SUCCESS, "got %lu\n", Error);
    ok(Calls == 3, "the extents took %lu calls\n", Calls);
    ok(Count == ARRAYSIZE(Stream) - 1, "got %lu extents\n", Count);
    for (Index = Source = 0; Index < Count && Source < ARRAYSIZE(Stream); ++Index, ++Source)
    {
        if (Stream[Source].Lcn == DEFRAG_NO_CLUSTER)
            ++Source;
        ok(!memcmp(&Extents[Index], &Stream[Source], sizeof(*Extents)), "extent %lu is %I64u at %I64u for %I64u\n", Index,
           Extents[Index].Vcn, Extents[Index].Lcn, Extents[Index].Count);
    }
    free(Extents);

    ResetControl(1, ERROR_HANDLE_EOF);
    Error = DefragReadExtents(NULL, &Extents, &Count);
    ok(Error == ERROR_SUCCESS && !Count && !Extents, "a file without clusters gave %lu and %lu extents\n", Error, Count);

    ResetControl(2, ERROR_ACCESS_DENIED);
    Error = DefragReadExtents(NULL, &Extents, &Count);
    ok(Error == ERROR_ACCESS_DENIED && !Count && !Extents, "a failed part gave %lu and %lu extents\n", Error, Count);

    ResetControl(0, 0);
    Stuck = TRUE;
    Error = DefragReadExtents(NULL, &Extents, &Count);
    ok(Calls == 2, "an answer without progress took %lu calls\n", Calls);
    free(Extents);
}

static VOID
TestBitmap(PDEFRAG_VOLUME Volume)
{
    ULONGLONG Clusters;
    PUCHAR Bitmap;
    ULONG Index;
    DWORD Error;

    for (Index = 0; Index < sizeof(Disk); ++Index)
        Disk[Index] = (UCHAR)(Index * 37 + 11);
    ResetControl(0, 0);
    Error = DefragReadBitmap(Volume, &Bitmap, &Clusters);
    ok(Error == ERROR_SUCCESS, "got %lu\n", Error);
    ok(Calls == 3, "the bitmap took %lu calls\n", Calls);
    ok(Clusters == BITMAP_CLUSTERS, "got %I64u clusters\n", Clusters);
    ok(Bitmap && !memcmp(Bitmap, Disk, sizeof(Disk)), "the bitmap differs\n");
    free(Bitmap);

    ResetControl(2, ERROR_NOT_READY);
    Error = DefragReadBitmap(Volume, &Bitmap, &Clusters);
    ok(Error == ERROR_NOT_READY && !Bitmap, "a failed part gave %lu and %p\n", Error, Bitmap);

    ResetControl(0, 0);
    Stuck = TRUE;
    Error = DefragReadBitmap(Volume, &Bitmap, &Clusters);
    ok(Error == ERROR_INVALID_DATA && !Bitmap && Calls == 2, "an unfinished bitmap gave %lu after %lu calls\n", Error, Calls);
}

START_TEST(volume)
{
    DEFRAG_VOLUME Volume = { L"" };
    DEFRAG_GEOMETRY Geometry;
    DWORD Error;

    TestExtents();
    TestBitmap(&Volume);

    ResetControl(0, 0);
    Error = DefragMove(&Volume, (HANDLE)0x1234, 70, 9000, 33);
    ok(Error == ERROR_SUCCESS, "got %lu\n", Error);
    ok(Moved.FileHandle == (HANDLE)0x1234 && Moved.StartingVcn.QuadPart == 70 && Moved.StartingLcn.QuadPart == 9000 &&
       Moved.ClusterCount == 33, "moved %lu clusters from %I64d to %I64d\n", Moved.ClusterCount, Moved.StartingVcn.QuadPart,
       Moved.StartingLcn.QuadPart);
    ResetControl(1, ERROR_ACCESS_DENIED);
    Error = DefragMove(&Volume, NULL, 0, 0, 1);
    ok(Error == ERROR_ACCESS_DENIED, "got %lu\n", Error);

    ResetControl(0, 0);
    Error = DefragQueryGeometry(&Volume, &Geometry);
    ok(Error == ERROR_SUCCESS, "got %lu\n", Error);
    ok(Geometry.HasMft && Geometry.TotalClusters == 5000 && Geometry.BytesPerCluster == 4096, "got %I64u clusters of %lu\n",
       Geometry.TotalClusters, Geometry.BytesPerCluster);
    ok(Geometry.MftRecords == 100, "got %I64u file records\n", Geometry.MftRecords);

    ok(DefragOpenVolume(L"C", FALSE, &Volume) == ERROR_INVALID_NAME, "a letter alone was taken\n");
    ok(DefragOpenVolume(L"hello", FALSE, &Volume) == ERROR_INVALID_NAME, "a word was taken\n");
    Error = DefragOpenVolume(L"C:", FALSE, &Volume);
    ok(Error == ERROR_SUCCESS, "opening C: gave %lu\n", Error);
    ok(!wcscmp(Volume.Root, L"C:\\") && !wcsncmp(Volume.Name, L"\\\\?\\Volume{", 11), "got '%ls' and '%ls'\n", Volume.Root,
       Volume.Name);
}
