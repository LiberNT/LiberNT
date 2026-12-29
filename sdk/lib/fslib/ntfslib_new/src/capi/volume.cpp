/*
 * PROJECT:     ReactOS NTFS library
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     C interface for Volume class
 * COPYRIGHT:   Copyright 2026 Carl Bialorucki <carl.bialorucki@reactos.org>
 */

#include "ntfslib_new.h"
#include "ntfslib_new_internal.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Applied to volumes subsequently opened by this library instance. */
BOOLEAN NtfsDefaultShowMetadataFiles = FALSE;
BOOLEAN NtfsDefaultGenerate8dot3Names = FALSE;
BOOLEAN NtfsDefaultReadOnlyMode = FALSE;

void
NtfsSetShowMetadataFiles(
    _In_ BOOLEAN Show)
{
    NtfsDefaultShowMetadataFiles = Show;
}

void
NtfsSetGenerate8dot3Names(
    _In_ BOOLEAN Generate)
{
    NtfsDefaultGenerate8dot3Names = Generate;
}

void
NtfsSetReadOnlyMode(
    _In_ BOOLEAN ReadOnly)
{
    NtfsDefaultReadOnlyMode = ReadOnly;
}

NTSTATUS
NtfsVolumeGetADSPreference(
    _In_ PNtfsVolume DiskVolume,
    _In_ PUNICODE_STRING FileName,
    _Out_ AttributeType* RequestedType,
    _Out_ PWSTR* RequestedStream)
{
    return reinterpret_cast<PVolume>(DiskVolume)->GetADSPreference(FileName,
                                                                   RequestedType,
                                                                   RequestedStream);
}

NTSTATUS
NtfsVolumeReadSecurityDescriptorById(
    _In_ PNtfsVolume DiskVolume,
    _In_ ULONG SecurityId,
    _In_opt_ PUCHAR Buffer,
    _Inout_ PULONG BufferLength)
{
    if (!DiskVolume)
        return STATUS_INVALID_PARAMETER;
    return reinterpret_cast<PVolume>(DiskVolume)->
        ReadSecurityDescriptorById(
            SecurityId,
            Buffer,
            BufferLength);
}

NTSTATUS
NtfsVolumeNextReparsePoint(
    _In_ PNtfsVolume DiskVolume,
    _In_ ULONG StartTag,
    _In_ ULONGLONG StartFileReference,
    _In_ BOOLEAN Inclusive,
    _Out_ PULONG Tag,
    _Out_ PULONGLONG FileReference)
{
    if (!DiskVolume)
        return STATUS_INVALID_PARAMETER;
    return NtfsNextReparseIndexEntry(reinterpret_cast<PVolume>(DiskVolume),
                                     StartTag,
                                     StartFileReference,
                                     Inclusive,
                                     Tag,
                                     FileReference);
}

NTSTATUS
NtfsVolumeCheckObjectIdSupport(
    _In_ PNtfsVolume DiskVolume)
{
    if (!DiskVolume)
        return STATUS_INVALID_PARAMETER;
    return NtfsCheckObjectIdSupport(reinterpret_cast<PVolume>(DiskVolume));
}

NTSTATUS
NtfsVolumeReadObjectId(
    _In_ PNtfsVolume DiskVolume,
    _Out_ PObjectIdEx ObjectId)
{
    PVolume Volume = reinterpret_cast<PVolume>(DiskVolume);
    PFileRecord VolumeFile = NULL;
    NTSTATUS Status;

    if (!Volume || !Volume->MFT || !ObjectId)
        return STATUS_INVALID_PARAMETER;
    Status = Volume->MFT->GetFileRecord(_Volume, &VolumeFile);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = VolumeFile->ReadObjectId(ObjectId);
    delete VolumeFile;
    return Status;
}

void
NtfsVolumeDestroy(
    _In_opt_ PNtfsVolume DiskVolume)
{
    delete reinterpret_cast<PVolume>(DiskVolume);
}

ULONG
NtfsVolumeGetBytesPerSector(
    _In_ PNtfsVolume DiskVolume)
{
    return reinterpret_cast<PVolume>(DiskVolume)->BytesPerSector;
}

UINT64
NtfsVolumeGetClustersInVolume(
    _In_ PNtfsVolume DiskVolume)
{
    return reinterpret_cast<PVolume>(DiskVolume)->ClustersInVolume;
}

UINT64
NtfsVolumeGetReservedClusters(
    _In_ PNtfsVolume DiskVolume)
{
    return reinterpret_cast<PVolume>(DiskVolume)->GetReservedClusters();
}

UINT64
NtfsVolumeGetReservedClustersEx(
    _In_ PNtfsVolume DiskVolume,
    _Out_ UINT64 *StorageReserve)
{
    return reinterpret_cast<PVolume>(DiskVolume)->GetReservedClusters(StorageReserve);
}

NTSTATUS
NtfsVolumeReloadSize(
    _In_ PNtfsVolume DiskVolume)
{
    if (!DiskVolume)
        return STATUS_INVALID_PARAMETER;
    return reinterpret_cast<PVolume>(DiskVolume)->ReloadSize();
}

void
NtfsVolumeSetAllocationLimit(
    _In_ PNtfsVolume DiskVolume,
    _In_ ULONGLONG ClusterLimit)
{
    if (DiskVolume)
        reinterpret_cast<PVolume>(DiskVolume)->AllocationLimit = ClusterLimit;
}

NTSTATUS
NtfsVolumeAreClustersFree(
    _In_ PNtfsVolume DiskVolume,
    _In_ ULONGLONG StartingLcn,
    _In_ ULONGLONG EndingLcn,
    _Out_ PBOOLEAN Free)
{
    if (!DiskVolume)
        return STATUS_INVALID_PARAMETER;
    return reinterpret_cast<PVolume>(DiskVolume)->AreClustersFree(
        StartingLcn,
        EndingLcn,
        Free);
}

NTSTATUS
NtfsVolumeGetFreeClusters(
    _In_ PNtfsVolume DiskVolume,
    _Out_ PLARGE_INTEGER FreeClusters)
{
    return reinterpret_cast<PVolume>(DiskVolume)->GetFreeClusters(FreeClusters);
}

NTSTATUS
NtfsVolumeQueryInformation(
    _In_ PNtfsVolume DiskVolume,
    _Out_ PNtfsVolumeInformation Information)
{
    if (!DiskVolume)
        return STATUS_INVALID_PARAMETER;
    return reinterpret_cast<PVolume>(DiskVolume)->
        QueryInformation(Information);
}

NTSTATUS
NtfsVolumeReadBitmap(
    _In_ PNtfsVolume DiskVolume,
    _In_ ULONGLONG StartingLcn,
    _Out_ PULONGLONG ReturnedStartingLcn,
    _Out_ PULONGLONG BitmapSize,
    _Out_opt_ PUCHAR Bitmap,
    _Inout_ PULONG BitmapLength)
{
    if (!DiskVolume)
        return STATUS_INVALID_PARAMETER;
    return reinterpret_cast<PVolume>(DiskVolume)->ReadBitmap(
        StartingLcn,
        ReturnedStartingLcn,
        BitmapSize,
        Bitmap,
        BitmapLength);
}

PNtfsLogFileService
NtfsVolumeGetLFS(
    _In_ PNtfsVolume DiskVolume)
{
    return reinterpret_cast<PNtfsLogFileService>(
        reinterpret_cast<PVolume>(DiskVolume)->LFS);
}

PNtfsMasterFileTable
NtfsVolumeGetMft(
    _In_ PNtfsVolume DiskVolume)
{
    return reinterpret_cast<PNtfsMasterFileTable>(
        reinterpret_cast<PVolume>(DiskVolume)->MFT);
}

BOOLEAN
NtfsVolumeIsWimDataSource(
    _In_ PNtfsVolume DiskVolume,
    _In_ ULONG RecordNumber)
{
    return DiskVolume &&
           reinterpret_cast<PVolume>(DiskVolume)->IsWimDataSource(RecordNumber);
}

USHORT
NtfsVolumeGetMajorVersion(
    _In_ PNtfsVolume DiskVolume)
{
    return reinterpret_cast<PVolume>(DiskVolume)->NtfsMajorVersion;
}

USHORT
NtfsVolumeGetMinorVersion(
    _In_ PNtfsVolume DiskVolume)
{
    return reinterpret_cast<PVolume>(DiskVolume)->NtfsMinorVersion;
}

UINT8
NtfsVolumeGetSectorsPerCluster(
    _In_ PNtfsVolume DiskVolume)
{
    return reinterpret_cast<PVolume>(DiskVolume)->SectorsPerCluster;
}

UINT64
NtfsVolumeGetSerialNumber(
    _In_ PNtfsVolume DiskVolume)
{
    return reinterpret_cast<PVolume>(DiskVolume)->SerialNumber;
}

NTSTATUS
NtfsVolumeGetVolumeLabel(
    _In_ PNtfsVolume DiskVolume,
    _Out_ PWSTR VolumeLabel,
    _Out_ PUSHORT Length)
{
    return reinterpret_cast<PVolume>(DiskVolume)->GetVolumeLabel(VolumeLabel, Length);
}

BOOLEAN
NtfsVolumeIsReadOnly(
    _In_ PNtfsVolume DiskVolume)
{
    return reinterpret_cast<PVolume>(DiskVolume)->IsReadOnly;
}

NTSTATUS
NtfsVolumeSetVolumeLabel(
    _In_ PNtfsVolume DiskVolume,
    _In_ PWSTR VolumeLabel,
    _In_ ULONG Length)
{
    return reinterpret_cast<PVolume>(DiskVolume)->SetVolumeLabel(VolumeLabel, Length);
}

NTSTATUS
NtfsVolumeQueryFlags(
    _In_ PNtfsVolume DiskVolume,
    _Out_ PUSHORT Flags)
{
    return reinterpret_cast<PVolume>(DiskVolume)->QueryVolumeFlags(Flags);
}

NTSTATUS
NtfsVolumeSetFlags(
    _In_ PNtfsVolume DiskVolume,
    _In_ USHORT Set,
    _In_ USHORT Clear)
{
    return reinterpret_cast<PVolume>(DiskVolume)->SetVolumeFlags(Set, Clear);
}

NTSTATUS
NtfsVolumeTrackUse(
    _In_ PNtfsVolume DiskVolume,
    _In_ BOOLEAN Enable)
{
    PVolume Volume = reinterpret_cast<PVolume>(DiskVolume);
    NTSTATUS Status = STATUS_SUCCESS;

    if (!Enable)
        Status = Volume->SettleUse();
    if (NT_SUCCESS(Status))
        Volume->TracksUse = Enable && !Volume->IsReadOnly;
    return Status;
}

NTSTATUS
NtfsVolumeSettle(
    _In_ PNtfsVolume DiskVolume)
{
    return reinterpret_cast<PVolume>(DiskVolume)->SettleUse();
}

BOOLEAN
NtfsVolumeNeedsStartupRepair(
    _In_ USHORT Flags)
{
    return (Flags & VOL_DIRTY) != 0 &&
           (Flags & (VOL_FULL_CHKDSK | VOL_ONLINE_SCAN)) != VOL_ONLINE_SCAN;
}

#ifdef __cplusplus
}
#endif
