/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     4Kn sector-size defaults in FormatComputeLayout and ClusterSize clamping in NtfsFormat
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define NTOS_MODE_USER
#include <ndk/umtypes.h>
#include <ndk/iofuncs.h>
#include <ndk/kefuncs.h>
#include <ndk/obfuncs.h>
#include <ndk/rtlfuncs.h>
#include <fmifs/fmifs.h>
#include <ntfsformat.h>
#include <stdio.h>
#include <string.h>

#include "sdk/lib/fslib/ntfslib/ntfslib.c"
#include <hostcheck.h>

static ULONG TestBytesPerSector;
static ULONGLONG TestPartitionLength;
static NtfsFormatParameters CapturedParams;
static ULONG FormatCalls;

NTSTATUS NTAPI NtOpenFile(PHANDLE Handle, ACCESS_MASK Access, POBJECT_ATTRIBUTES Attributes,
                          PIO_STATUS_BLOCK Io, ULONG Share, ULONG Options)
{
    *Handle = (HANDLE)(ULONG_PTR)0x42;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI NtClose(HANDLE Handle)
{
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI NtQuerySystemTime(PLARGE_INTEGER SystemTime)
{
    SystemTime->QuadPart = 0;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI NtWriteFile(HANDLE FileHandle, HANDLE Event, PIO_APC_ROUTINE ApcRoutine,
                           PVOID ApcContext, PIO_STATUS_BLOCK IoStatusBlock, PVOID Buffer,
                           ULONG Length, PLARGE_INTEGER ByteOffset, PULONG Key)
{
    IoStatusBlock->Status = STATUS_SUCCESS;
    IoStatusBlock->Information = Length;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI NtFsControlFile(HANDLE Handle, HANDLE Event, PIO_APC_ROUTINE Apc, PVOID ApcContext,
                               PIO_STATUS_BLOCK Io, ULONG Code, PVOID Input, ULONG InputLength,
                               PVOID Output, ULONG OutputLength)
{
    Io->Status = STATUS_SUCCESS;
    Io->Information = 0;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI NtDeviceIoControlFile(HANDLE Handle, HANDLE Event, PIO_APC_ROUTINE Apc,
                                     PVOID ApcContext, PIO_STATUS_BLOCK Io, ULONG Code,
                                     PVOID Input, ULONG InputLength, PVOID Output, ULONG OutputLength)
{
    if (Code == IOCTL_DISK_GET_DRIVE_GEOMETRY)
    {
        PDISK_GEOMETRY Geometry = Output;

        memset(Geometry, 0, sizeof(*Geometry));
        Geometry->BytesPerSector = TestBytesPerSector;
        Geometry->SectorsPerTrack = 63;
        Geometry->TracksPerCylinder = 255;
        Geometry->Cylinders.QuadPart = TestPartitionLength / (63ULL * 255ULL * TestBytesPerSector);
        Io->Status = STATUS_SUCCESS;
        Io->Information = sizeof(*Geometry);
        return STATUS_SUCCESS;
    }
    if (Code == IOCTL_DISK_GET_PARTITION_INFO_EX)
    {
        PPARTITION_INFORMATION_EX Info = Output;

        memset(Info, 0, sizeof(*Info));
        Info->PartitionStyle = PARTITION_STYLE_GPT;
        Info->PartitionLength.QuadPart = TestPartitionLength;
        Io->Status = STATUS_SUCCESS;
        Io->Information = sizeof(*Info);
        return STATUS_SUCCESS;
    }
    return STATUS_INVALID_DEVICE_REQUEST;
}

NTSTATUS NtfsVolumeFormat(const NtfsFormatParameters *Parameters)
{
    FormatCalls++;
    CapturedParams = *Parameters;
    return STATUS_SUCCESS;
}

typedef struct _FORMAT_CONTEXT_MOCK
{
    const NtfsFormatParameters *Params;
    ULONG BytesPerSector;
    ULONG SectorsPerCluster;
    ULONG ClusterSize;
    ULONG MftRecordSize;
    ULONG IndexRecordSize;
    ULONGLONG UsableSectors;
    ULONGLONG TotalClusters;
    ULONGLONG SerialNumber;
    ULONGLONG CurrentTime;
    ULONGLONG BootLcn, BootClusters;
    ULONGLONG MftLcn, MftClusters;
    ULONGLONG MftBitmapLcn, MftBitmapClusters;
    ULONGLONG LogFileLcn, LogFileClusters;
    ULONGLONG BitmapLcn, BitmapClusters;
    ULONGLONG UpCaseLcn, UpCaseClusters;
    ULONGLONG AttrDefLcn, AttrDefClusters;
    ULONGLONG RootIndexLcn, RootIndexClusters;
    ULONGLONG MftMirrLcn, MftMirrClusters;
    ULONGLONG SecureSdsLcn, SecureSdsClusters;
    ULONGLONG HeadEndLcn;
    ULONG MftRecordCount;
    ULONGLONG MftDataSize;
    ULONGLONG MftBitmapDataSize;
    ULONGLONG LogFileSize;
    ULONGLONG BitmapDataSize;
    ULONGLONG SecureSdsDataSize;
} FormatContext;
typedef FormatContext *PFormatContext;

#define FormatMirrorRecords(Ctx) \
    ((Ctx)->ClusterSize / (Ctx)->MftRecordSize > 4 ? (Ctx)->ClusterSize / (Ctx)->MftRecordSize : 4)

static ULONG FormatChooseSectorsPerCluster(ULONGLONG VolumeSize, ULONG BytesPerSector)
{
    return 1;
}

static ULONGLONG FormatChooseLogFileSize(ULONGLONG PartitionSize, ULONGLONG VolumeSize)
{
    return 2ULL * 1024 * 1024;
}

static ULONGLONG FormatChooseMftOffset(ULONGLONG PartitionSize)
{
    return PartitionSize / 3;
}

static ULONGLONG FormatClustersFor(PFormatContext Ctx, ULONGLONG Bytes)
{
    return (Bytes + Ctx->ClusterSize - 1) / Ctx->ClusterSize;
}

static ULONGLONG FormatSecureStreamSize(void)
{
    return 4096;
}

static ULONGLONG FormatAllocate(ULONGLONG *NextLcn, ULONGLONG ClusterCount, ULONGLONG *OutClusters)
{
    ULONGLONG Lcn = *NextLcn;

    *OutClusters = ClusterCount;
    *NextLcn = Lcn + ClusterCount;
    return Lcn;
}

#define NTFS_MFT_INITIAL_SIZE (256 * 1024)
#define NTFS_MFT_INITIAL_SIZE_MAX_CLUSTER (32 * 1024)
#define NTFS_MFT_NEAR_OFFSET (1024ULL * 1024 * 1024)
#define NTFS_MFT_FAR_OFFSET (3072ULL * 1024 * 1024)
#define NTFS_BOOT_AREA_SIZE 8192
#define NTFS_UPCASE_SIZE (65536 * 2)
#define NTFS_ATTRDEF_SIZE (16 * 160)
#ifndef ALIGN_UP_BY
#define ALIGN_UP_BY(length, alignment) (((length) + (alignment) - 1) & ~((alignment) - 1))
#endif

#include "format_compute_layout_extracted.inc"

static BOOLEAN NTAPI QuietCallback(CALLBACKCOMMAND Command, ULONG Modifier, PVOID Argument)
{
    return TRUE;
}

int main(void)
{
    UNICODE_STRING Root = RTL_CONSTANT_STRING(L"\\Device\\HarddiskVolume1");
    UNICODE_STRING Label = RTL_CONSTANT_STRING(L"LiberNT");
    NtfsFormatParameters Params;
    FormatContext Ctx;

    TestBytesPerSector = 4096;
    TestPartitionLength = 256ULL * 1024 * 1024;

    FormatCalls = 0;
    HOST_CHECK(NtfsFormat(&Root, QuietCallback, TRUE, FALSE, FixedMedia, &Label, 512));
    HOST_CHECK_MSG(FormatCalls == 1 && CapturedParams.SectorsPerCluster == 1,
                   "4Kn ClusterSize=512 produced SectorsPerCluster=%lu",
                   (unsigned long)CapturedParams.SectorsPerCluster);

    FormatCalls = 0;
    HOST_CHECK(NtfsFormat(&Root, QuietCallback, TRUE, FALSE, FixedMedia, &Label, 8192));
    HOST_CHECK(FormatCalls == 1 && CapturedParams.SectorsPerCluster == 2);

    FormatCalls = 0;
    HOST_CHECK(NtfsFormat(&Root, QuietCallback, TRUE, FALSE, FixedMedia, &Label, 0));
    HOST_CHECK(FormatCalls == 1 && CapturedParams.SectorsPerCluster == 0);

    TestBytesPerSector = 512;
    FormatCalls = 0;
    HOST_CHECK(NtfsFormat(&Root, QuietCallback, TRUE, FALSE, FixedMedia, &Label, 4096));
    HOST_CHECK(FormatCalls == 1 && CapturedParams.SectorsPerCluster == 8);

    memset(&Params, 0, sizeof(Params));
    memset(&Ctx, 0, sizeof(Ctx));
    Params.BytesPerSector = 4096;
    Params.TotalSectors = (256ULL * 1024 * 1024) / 4096;
    Ctx.Params = &Params;
    HOST_CHECK_MSG(FormatComputeLayout(&Ctx) == STATUS_SUCCESS,
                   "FormatComputeLayout rejected 4Kn default record sizes");
    HOST_CHECK_MSG(Ctx.MftRecordSize == 4096 && Ctx.IndexRecordSize == 4096,
                   "4Kn defaults Mft=%lu Index=%lu",
                   (unsigned long)Ctx.MftRecordSize, (unsigned long)Ctx.IndexRecordSize);

    memset(&Params, 0, sizeof(Params));
    memset(&Ctx, 0, sizeof(Ctx));
    Params.BytesPerSector = 512;
    Params.TotalSectors = (256ULL * 1024 * 1024) / 512;
    Ctx.Params = &Params;
    HOST_CHECK(FormatComputeLayout(&Ctx) == STATUS_SUCCESS);
    HOST_CHECK(Ctx.MftRecordSize == 1024 && Ctx.IndexRecordSize == 4096);

    memset(&Params, 0, sizeof(Params));
    memset(&Ctx, 0, sizeof(Ctx));
    Params.BytesPerSector = 2048;
    Params.SectorsPerCluster = 2;
    Params.TotalSectors = (128ULL * 1024 * 1024) / 2048;
    Ctx.Params = &Params;
    HOST_CHECK(FormatComputeLayout(&Ctx) == STATUS_INVALID_PARAMETER);

    return HOST_CHECK_DONE();
}
