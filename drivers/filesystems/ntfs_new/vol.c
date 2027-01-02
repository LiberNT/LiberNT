/*
 * PROJECT:     ReactOS Kernel
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     Source file for the ntfs_new volume management
 * COPYRIGHT:   Copyright 2024 Carl Bialorucki <carl.bialorucki@reactos.org>
 *              Copyright 2024 Justin Miller <justin.miller@reactos.org>
 *              Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "ntfspch.h"

extern NPAGED_LOOKASIDE_LIST FileCBLookasideList;

NTSTATUS
NtfsRefreshDirectoryRecord(_In_ PVolumeContextBlock VolCB,
                            _In_ PFileContextBlock FileCB)
{
    PNtfsFileRecord FreshRecord = NULL;
    PFileRecordHeader Header;
    ULONGLONG FileReference;
    NTSTATUS Status;

    if (!VolCB || !VolCB->DiskVolume || !FileCB || !FileCB->FileRec)
        return STATUS_INVALID_PARAMETER;

    ASSERT(ExIsResourceAcquiredExclusiveLite(&VolCB->MetadataResource));
    Status = NtfsFileRecordSetAutomaticTimestampMask(FileCB->FileRec,
                                                     FileCB->AutomaticTimestampMask);
    if (!NT_SUCCESS(Status))
        return Status;
    Header = NtfsFileRecordGetHeader(FileCB->FileRec);
    if (!(Header->Flags & FR_IS_DIRECTORY))
        return STATUS_SUCCESS;

    FileReference = FileCB->StreamCB
        ? FileCB->StreamCB->FileReference
        : NtfsFileRecordGetReference(FileCB->FileRec);
    Status = NtfsMasterFileTableGetFileRecordByReference(
        NtfsVolumeGetMft(VolCB->DiskVolume), FileReference, &FreshRecord);
    if (NT_SUCCESS(Status) &&
        !(NtfsFileRecordGetHeader(FreshRecord)->Flags & FR_IS_DIRECTORY))
    {
        Status = STATUS_FILE_CORRUPT_ERROR;
    }
    if (NT_SUCCESS(Status))
        Status = NtfsFileRecordRefresh(FileCB->FileRec, FreshRecord);
    if (FreshRecord)
        NtfsFileRecordDestroy(FreshRecord);
    return Status;
}

//TODO:

static
NTSTATUS
NtfsGetVolumeInformation(PDEVICE_OBJECT DeviceObject,
                         PFILE_FS_VOLUME_INFORMATION Buffer,
                         PULONG Length)
{
    static WCHAR VolumeFileName[] = L"\\$Volume";
    PVolumeContextBlock VolCB = (PVolumeContextBlock)DeviceObject->DeviceExtension;
    ULONG LabelOffset = FIELD_OFFSET(FILE_FS_VOLUME_INFORMATION, VolumeLabel);
    PNtfsFileRecord VolumeRecord = NULL;
    NtfsFileBasicInformation Basic;
    ULONG RemainingNameLength = 0;
    ULONG BytesToCopy;
    NTSTATUS Status = STATUS_SUCCESS;

    if (*Length < LabelOffset)
        return STATUS_INFO_LENGTH_MISMATCH;

    Buffer->VolumeSerialNumber = DeviceObject->Vpb->SerialNumber;
    Buffer->VolumeLabelLength = DeviceObject->Vpb->VolumeLabelLength;

    Buffer->VolumeCreationTime.QuadPart = 0;
    if (VolCB->DiskVolume)
    {
        ASSERT(ExIsResourceAcquiredExclusiveLite(&VolCB->MetadataResource));
        if (NT_SUCCESS(NtfsMasterFileTableGetFileRecordFromQueryEx(NtfsVolumeGetMft(VolCB->DiskVolume),
                                                                   VolumeFileName,
                                                                   ARRAYSIZE(VolumeFileName) - 1,
                                                                   TRUE,
                                                                   &RemainingNameLength,
                                                                   &VolumeRecord)) &&
            RemainingNameLength == 0 && VolumeRecord &&
            NT_SUCCESS(NtfsFileRecordGetBasicInformation(VolumeRecord, &Basic)))
        {
            Buffer->VolumeCreationTime.QuadPart = Basic.CreationTime;
        }
        if (VolumeRecord)
            NtfsFileRecordDestroy(VolumeRecord);
    }
    Buffer->SupportsObjects = TRUE;

    BytesToCopy = min(*Length - LabelOffset, (ULONG)DeviceObject->Vpb->VolumeLabelLength);
    if (BytesToCopy < DeviceObject->Vpb->VolumeLabelLength)
        Status = STATUS_BUFFER_OVERFLOW;

    RtlCopyMemory(Buffer->VolumeLabel,
                  DeviceObject->Vpb->VolumeLabel,
                  BytesToCopy);

    *Length -= LabelOffset + BytesToCopy;

    return Status;
}

static
NTSTATUS
NtfsGetSectorSizeInfo(PVolumeContextBlock VolCB,
                      PFILE_FS_SECTOR_SIZE_INFORMATION Buffer,
                      PULONG Length)
{
    NTSTATUS Status;

    if (*Length < sizeof(FILE_FS_SECTOR_SIZE_INFORMATION))
        return STATUS_BUFFER_OVERFLOW;

    if (!VolCB->StorageDevice)
        return STATUS_INVALID_DEVICE_STATE;

    Status = FsRtlGetSectorSizeInformation(VolCB->StorageDevice, Buffer);
    if (NT_SUCCESS(Status))
        *Length -= sizeof(FILE_FS_SECTOR_SIZE_INFORMATION);

    return Status;
}

static
NTSTATUS
NtfsGetDeviceInfo(PVolumeContextBlock VolCB,
                  PFILE_FS_DEVICE_INFORMATION Buffer,
                  PULONG Length)
{
    if (*Length < sizeof(FILE_FS_DEVICE_INFORMATION))
        return STATUS_BUFFER_OVERFLOW;

    if (!VolCB->StorageDevice)
        return STATUS_INVALID_DEVICE_STATE;

    Buffer->DeviceType = FILE_DEVICE_DISK;
    Buffer->Characteristics = VolCB->StorageDevice->Characteristics;
    *Length -= sizeof(FILE_FS_DEVICE_INFORMATION);
    return STATUS_SUCCESS;
}

typedef struct _NTFS_ALLOCATION_RESERVES
{
    ULONGLONG Total;
    ULONGLONG Storage;
} NTFS_ALLOCATION_RESERVES, *PNTFS_ALLOCATION_RESERVES;

static
NTSTATUS
NtfsGetSizeInfo(PDEVICE_OBJECT DeviceObject,
                PFILE_FS_SIZE_INFORMATION Buffer,
                PULONG Length,
                _Out_opt_ PNTFS_ALLOCATION_RESERVES Reserves)
{
    PVolumeContextBlock VolCB = (PVolumeContextBlock)DeviceObject->DeviceExtension;
    PNtfsVolume DiskVolume;
    LARGE_INTEGER FreeClusters;
    ULONGLONG Reserved, StorageReserve;
    NTSTATUS Status;

    if (*Length < sizeof(FILE_FS_SIZE_INFORMATION))
        return STATUS_BUFFER_OVERFLOW;

    DiskVolume = VolCB->DiskVolume;

    if (!DiskVolume)
        return STATUS_INSUFFICIENT_RESOURCES;

    ASSERT(ExIsResourceAcquiredExclusiveLite(&VolCB->MetadataResource));
    Status = NtfsVolumeGetFreeClusters(DiskVolume, &FreeClusters);
    Buffer->TotalAllocationUnits.QuadPart = NtfsVolumeGetClustersInVolume(DiskVolume);
    Reserved = NtfsVolumeGetReservedClustersEx(DiskVolume, &StorageReserve);
    if (!NT_SUCCESS(Status))
        return Status;
    if (FreeClusters.QuadPart < 0 || FreeClusters.QuadPart > Buffer->TotalAllocationUnits.QuadPart)
        return STATUS_FILE_CORRUPT_ERROR;

    Reserved = min(Reserved, (ULONGLONG)FreeClusters.QuadPart);
    Buffer->AvailableAllocationUnits.QuadPart = FreeClusters.QuadPart - (LONGLONG)Reserved;
    if (Reserves)
    {
        Reserves->Total = Reserved;
        Reserves->Storage = min(Reserved, StorageReserve);
    }
    Buffer->SectorsPerAllocationUnit = NtfsVolumeGetSectorsPerCluster(DiskVolume);
    Buffer->BytesPerSector = NtfsVolumeGetBytesPerSector(DiskVolume);

    *Length -= sizeof(FILE_FS_SIZE_INFORMATION);

    return STATUS_SUCCESS;
}

static
NTSTATUS
NtfsGetFullSizeInfo(PDEVICE_OBJECT DeviceObject,
                    PFILE_FS_FULL_SIZE_INFORMATION Buffer,
                    PULONG Length)
{
    FILE_FS_SIZE_INFORMATION SizeInfo;
    ULONG SizeLength = sizeof(SizeInfo);
    NTSTATUS Status;

    if (*Length < sizeof(FILE_FS_FULL_SIZE_INFORMATION))
        return STATUS_BUFFER_OVERFLOW;

    Status = NtfsGetSizeInfo(DeviceObject, &SizeInfo, &SizeLength, NULL);
    if (!NT_SUCCESS(Status))
        return Status;

    Buffer->TotalAllocationUnits = SizeInfo.TotalAllocationUnits;
    Buffer->CallerAvailableAllocationUnits = SizeInfo.AvailableAllocationUnits;
    Buffer->ActualAvailableAllocationUnits = SizeInfo.AvailableAllocationUnits;
    Buffer->SectorsPerAllocationUnit = SizeInfo.SectorsPerAllocationUnit;
    Buffer->BytesPerSector = SizeInfo.BytesPerSector;

    *Length -= sizeof(FILE_FS_FULL_SIZE_INFORMATION);

    return STATUS_SUCCESS;
}

static
NTSTATUS
NtfsGetFullSizeInfoEx(PDEVICE_OBJECT DeviceObject,
                      PFILE_FS_FULL_SIZE_INFORMATION_EX Buffer,
                      PULONG Length)
{
    FILE_FS_FULL_SIZE_INFORMATION_EX Info;
    FILE_FS_SIZE_INFORMATION SizeInfo;
    ULONG SizeLength = sizeof(SizeInfo);
    NTFS_ALLOCATION_RESERVES Reserves;
    NTSTATUS Status;

    Status = NtfsGetSizeInfo(DeviceObject, &SizeInfo, &SizeLength, &Reserves);
    if (!NT_SUCCESS(Status))
        return Status;

    RtlZeroMemory(&Info, sizeof(Info));
    Info.ActualTotalAllocationUnits = SizeInfo.TotalAllocationUnits.QuadPart;
    Info.ActualAvailableAllocationUnits = SizeInfo.AvailableAllocationUnits.QuadPart;
    Info.CallerTotalAllocationUnits = Info.ActualTotalAllocationUnits;
    Info.CallerAvailableAllocationUnits = Info.ActualAvailableAllocationUnits;
    Info.UsedAllocationUnits = Info.ActualTotalAllocationUnits - Info.ActualAvailableAllocationUnits - Reserves.Total;
    Info.TotalReservedAllocationUnits = Reserves.Total;
    Info.VolumeStorageReserveAllocationUnits = Reserves.Storage;
    Info.SectorsPerAllocationUnit = SizeInfo.SectorsPerAllocationUnit;
    Info.BytesPerSector = SizeInfo.BytesPerSector;

    if (*Length < sizeof(Info))
    {
        RtlCopyMemory(Buffer, &Info, *Length);
        *Length = 0;
        return STATUS_BUFFER_OVERFLOW;
    }

    RtlCopyMemory(Buffer, &Info, sizeof(Info));
    *Length -= sizeof(Info);
    return STATUS_SUCCESS;
}

static
NTSTATUS
NtfsGetAttributeInfo(PNtfsVolume DiskVolume,
                     PFILE_FS_ATTRIBUTE_INFORMATION Buffer,
                     PULONG Length)
{
    NTSTATUS Status = STATUS_SUCCESS;
    ULONG NameOffset = FIELD_OFFSET(FILE_FS_ATTRIBUTE_INFORMATION, FileSystemName);
    ULONG BytesToCopy;
    WCHAR NameBuffer[40];
    UNICODE_STRING Name;
    PNtfsLogFileService LFS;

    if (*Length < NameOffset)
        return STATUS_INFO_LENGTH_MISMATCH;

    RtlInitEmptyUnicodeString(&Name, NameBuffer, sizeof(NameBuffer));
    if (gShowVersionInfo)
    {
        // Report "NTFS x.x, Client x.x"
        LFS = NtfsVolumeGetLFS(DiskVolume);
        Status = RtlUnicodeStringPrintf(&Name,
                                        L"NTFS %1ld.%1ld, Client %1ld.%1ld",
                                        NtfsVolumeGetMajorVersion(DiskVolume),
                                        NtfsVolumeGetMinorVersion(DiskVolume),
                                        NtfsLogFileServiceGetClientMajorVersion(LFS),
                                        NtfsLogFileServiceGetClientMinorVersion(LFS));
    }
    if (!gShowVersionInfo || !NT_SUCCESS(Status))
    {
        // Report "NTFS"
        RtlInitUnicodeString(&Name, L"NTFS");
    }

    /* For more information on FileSystemAttributes:
     * https://learn.microsoft.com/en-us/openspecs/windows_protocols/ms-smb/3065351b-0b78-4976-9a5a-11657d8857c7
     *
     * TODO: Add attributes as needed.
     */
    Buffer->FileSystemAttributes = FILE_CASE_SENSITIVE_SEARCH
                                   | FILE_CASE_PRESERVED_NAMES
                                   | FILE_UNICODE_ON_DISK
                                   | FILE_PERSISTENT_ACLS
                                   | FILE_NAMED_STREAMS
                                   | FILE_SUPPORTS_SPARSE_FILES
                                   | FILE_SUPPORTS_REPARSE_POINTS
                                   | FILE_SUPPORTS_HARD_LINKS
                                   | FILE_SUPPORTS_EXTENDED_ATTRIBUTES
                                   | FILE_SUPPORTS_POSIX_UNLINK_RENAME
                                   | FILE_SUPPORTS_OPEN_BY_FILE_ID
                                   | FILE_SUPPORTS_CASE_SENSITIVE_DIRS;

    if (NtfsVolumeGetSectorsPerCluster(DiskVolume) * NtfsVolumeGetBytesPerSector(DiskVolume) <= 4096)
        Buffer->FileSystemAttributes |= FILE_FILE_COMPRESSION;

    if (NtfsVolumeIsReadOnly(DiskVolume))
        Buffer->FileSystemAttributes |= FILE_READ_ONLY_VOLUME;
    else
        Buffer->FileSystemAttributes |= FILE_SUPPORTS_TRANSACTIONS;

    Buffer->MaximumComponentNameLength = 255;

    Status = STATUS_SUCCESS;
    BytesToCopy = min(*Length - NameOffset, (ULONG)Name.Length);
    if (BytesToCopy < Name.Length)
        Status = STATUS_BUFFER_OVERFLOW;

    Buffer->FileSystemNameLength = BytesToCopy;
    RtlCopyMemory(Buffer->FileSystemName, Name.Buffer, BytesToCopy);
    *Length -= NameOffset + BytesToCopy;
    return Status;
}

static
NTSTATUS
NtfsSetVolumeLabel(_In_ PDEVICE_OBJECT DeviceObject,
                   _In_ PFILE_FS_LABEL_INFORMATION NewLabel,
                   _In_ PULONG Length)
{
    NTSTATUS Status;
    PNtfsVolume DiskVolume;

    DiskVolume = ((PVolumeContextBlock)(DeviceObject->DeviceExtension))->DiskVolume;

    if (!DiskVolume || !NewLabel)
        return STATUS_INSUFFICIENT_RESOURCES;

    Status = NtfsVolumeSetVolumeLabel(DiskVolume,
                                      NewLabel->VolumeLabel,
                                      NewLabel->VolumeLabelLength);

    if (!NT_SUCCESS(Status))
        return Status;

    // Re-read volume label.
    Status = NtfsVolumeGetVolumeLabel(DiskVolume,
                                      DeviceObject->Vpb->VolumeLabel,
                                      &DeviceObject->Vpb->VolumeLabelLength);
    return Status;
}

/* GLOBALS *****************************************************************/
#ifdef ALLOC_PRAGMA
#pragma alloc_text(PAGE, NtfsFsdQueryVolumeInformation)
#pragma alloc_text(PAGE, NtfsFsdSetVolumeInformation)
#pragma alloc_text(PAGE, NtfsMountVolume)
#endif

/* FUNCTIONS ****************************************************************/
_Function_class_(IRP_MJ_QUERY_VOLUME_INFORMATION)
_Function_class_(DRIVER_DISPATCH)
NTSTATUS
NTAPI
NtfsFsdQueryVolumeInformation(_In_ PDEVICE_OBJECT VolumeDeviceObject,
                              _Inout_ PIRP Irp)
{
    /* Overview:
     * Returns file system information.
     * See: https://learn.microsoft.com/en-us/windows-hardware/drivers/ifs/irp-mj-query-volume-information
     */
    PIO_STACK_LOCATION IoStack;
    FS_INFORMATION_CLASS FSInfoRequest;
    PVolumeContextBlock VolCB;
    BOOLEAN Metadata;
    NTSTATUS Status;
    PVOID SystemBuffer;
    ULONG BufferLength;

    IoStack = IoGetCurrentIrpStackLocation(Irp);
    FSInfoRequest = IoStack->Parameters.QueryVolume.FsInformationClass;
    VolCB = (PVolumeContextBlock)VolumeDeviceObject->DeviceExtension;
    SystemBuffer = Irp->AssociatedIrp.SystemBuffer;
    BufferLength = IoStack->Parameters.QueryVolume.Length;

    Metadata = FSInfoRequest == FileFsVolumeInformation ||
               FSInfoRequest == FileFsSizeInformation ||
               FSInfoRequest == FileFsFullSizeInformation ||
               FSInfoRequest == FileFsFullSizeInformationEx ||
               FSInfoRequest == FileFsAttributeInformation;
    if (Metadata)
    {
        KeEnterCriticalRegion();
        NtfsAcquireMetadata(VolCB);
        Status = NtfsIsVolumeMounted(VolumeDeviceObject, IoStack);
        if (!NT_SUCCESS(Status))
            goto Done;
    }

    switch (FSInfoRequest)
    {
        case FileFsVolumeInformation:
            Status = NtfsGetVolumeInformation(VolumeDeviceObject,
                                              (PFILE_FS_VOLUME_INFORMATION)SystemBuffer,
                                              &BufferLength);
            break;
        case FileFsSizeInformation:
            Status = NtfsGetSizeInfo(VolumeDeviceObject,
                                     (PFILE_FS_SIZE_INFORMATION)SystemBuffer,
                                     &BufferLength, NULL);
            break;
        case FileFsAttributeInformation:
            Status = NtfsGetAttributeInfo(VolCB->DiskVolume,
                                          (PFILE_FS_ATTRIBUTE_INFORMATION)SystemBuffer,
                                          &BufferLength);
            break;
        case FileFsFullSizeInformation:
            Status = NtfsGetFullSizeInfo(VolumeDeviceObject,
                                         (PFILE_FS_FULL_SIZE_INFORMATION)SystemBuffer,
                                         &BufferLength);
            break;
        case FileFsFullSizeInformationEx:
            Status = NtfsGetFullSizeInfoEx(VolumeDeviceObject,
                                           (PFILE_FS_FULL_SIZE_INFORMATION_EX)SystemBuffer,
                                           &BufferLength);
            break;
        case FileFsDeviceInformation:
            Status = NtfsGetDeviceInfo(VolCB,
                                       (PFILE_FS_DEVICE_INFORMATION)SystemBuffer,
                                       &BufferLength);
            break;
        case FileFsControlInformation:
        case FileFsDriverPathInformation:
            Status = STATUS_NOT_IMPLEMENTED;
            break;
        case FileFsSectorSizeInformation:
            Status = NtfsIsVolumeMounted(VolumeDeviceObject, IoStack);
            if (NT_SUCCESS(Status))
            {
                Status = NtfsGetSectorSizeInfo(VolCB,
                                               (PFILE_FS_SECTOR_SIZE_INFORMATION)SystemBuffer,
                                               &BufferLength);
            }
            break;
        case FileFsObjectIdInformation:
        default:
            Status = STATUS_NOT_IMPLEMENTED;
            break;
    }

Done:
    if (Metadata)
    {
        NtfsReleaseMetadata(VolCB);
        KeLeaveCriticalRegion();
    }
    if (!NT_ERROR(Status))
        Irp->IoStatus.Information =
            IoStack->Parameters.QueryVolume.Length - BufferLength;
    else
        Irp->IoStatus.Information = 0;

    Irp->IoStatus.Status = Status;
    IoCompleteRequest(Irp, IO_DISK_INCREMENT);
    return Status;
}

_Function_class_(IRP_MJ_SET_VOLUME_INFORMATION)
_Function_class_(DRIVER_DISPATCH)
NTSTATUS
NTAPI
NtfsFsdSetVolumeInformation(_In_ PDEVICE_OBJECT VolumeDeviceObject,
                            _Inout_ PIRP Irp)
{
    /* Overview:
     * Handles requests to change file system information.
     * See: https://learn.microsoft.com/en-us/windows-hardware/drivers/ifs/irp-mj-set-volume-information
     */

    PIO_STACK_LOCATION IoStack;
    PVolumeContextBlock VolCB = VolumeDeviceObject->DeviceExtension;
    FS_INFORMATION_CLASS FSInfoRequest;
    NTSTATUS Status;
    PVOID SystemBuffer;
    ULONG BufferLength;

    IoStack = IoGetCurrentIrpStackLocation(Irp);
    FSInfoRequest = IoStack->Parameters.SetVolume.FsInformationClass;
    SystemBuffer = Irp->AssociatedIrp.SystemBuffer;
    BufferLength = IoStack->Parameters.SetVolume.Length;

    switch (FSInfoRequest)
    {
        case FileFsLabelInformation:
            KeEnterCriticalRegion();
            NtfsAcquireMetadata(VolCB);
            Status = NtfsVolumeChangeStatus(VolCB, IoStack->FileObject);
            if (NT_SUCCESS(Status))
            {
                Status = NtfsSetVolumeLabel(VolumeDeviceObject,
                                            (PFILE_FS_LABEL_INFORMATION)SystemBuffer,
                                            &BufferLength);
            }
            NtfsReleaseMetadata(VolCB);
            KeLeaveCriticalRegion();
            break;
        case FileFsControlInformation:
        case FileFsObjectIdInformation:
        default:
            Status = STATUS_NOT_IMPLEMENTED;
            break;
    }

    if (NT_SUCCESS(Status))
        Irp->IoStatus.Information =
            IoStack->Parameters.SetVolume.Length - BufferLength;
    else
        Irp->IoStatus.Information = 0;

    Irp->IoStatus.Status = Status;
    IoCompleteRequest(Irp, IO_DISK_INCREMENT);
    return Status;
}

_Requires_lock_held_(_Global_critical_region_)
NTSTATUS
NtfsMountVolume(IN PDEVICE_OBJECT TargetDeviceObject,
                IN PVPB Vpb,
                IN PDEVICE_OBJECT FsDeviceObject)
{
    PDEVICE_OBJECT FSDeviceObject;
    PNtfsVolume DiskVolume = NULL;
    NTSTATUS Status;
    PVolumeContextBlock VolCB;
    DISK_GEOMETRY DiskGeometry;
    ULONG Index;
    ULONG Size;
    BOOLEAN Prepared = FALSE;

    // Get disk geometry.
    Size = sizeof(DISK_GEOMETRY);
    Status = DeviceIoControl(TargetDeviceObject,
                             IOCTL_DISK_GET_DRIVE_GEOMETRY,
                             NULL,
                             0,
                             &DiskGeometry,
                             &Size,
                             TRUE);
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("Failed to query the disk geometry (Status %lx)\n", Status);
        goto Cleanup;
    }

    if (DiskGeometry.BytesPerSector != 512 &&
        DiskGeometry.BytesPerSector != 4096)
    {
        Status = STATUS_UNRECOGNIZED_VOLUME;
        goto Cleanup;
    }

    // Set up NTFS library to use disk routines.
    Status = NtfsDiskPrepareMountKm(TargetDeviceObject,
                                    DiskGeometry.BytesPerSector);

    if (!NT_SUCCESS(Status))
    {
        DPRINT1("Failed to prepare the disk for mounting (Status %lx)\n", Status);
        /* FIXME: the NTFS library handles only 512 and 4096-byte sectors, so 1024 and 2048-byte NTFS volumes stay unrecognized */
        if (Status == STATUS_INVALID_PARAMETER)
            Status = STATUS_UNRECOGNIZED_VOLUME;
        goto Cleanup;
    }
    Prepared = TRUE;

    /* Check if we're really NTFS. It's OK if we're not.
     * We're a boot driver, NT will try every possible filesystem.
     */
    Status = NtfsProbePartitionAndOpenVolumeEx(DiskGeometry.BytesPerSector,
                                               TargetDeviceObject,
                                               &DiskVolume);

    if (!NT_SUCCESS(Status))
        goto Cleanup;

    // Create file system device object.
    Status = IoCreateDevice(NtfsDriverObject,
                            sizeof(VolumeContextBlock),
                            NULL,
                            FILE_DEVICE_DISK_FILE_SYSTEM,
                            0,
                            FALSE,
                            &FSDeviceObject);

    if (!NT_SUCCESS(Status))
        goto Cleanup;

    // Do not force buffered or direct I/O at FS level; leave to I/O manager/CC
    if (TargetDeviceObject->AlignmentRequirement > FSDeviceObject->AlignmentRequirement)
        FSDeviceObject->AlignmentRequirement = TargetDeviceObject->AlignmentRequirement;
    FSDeviceObject->SectorSize = (USHORT)DiskGeometry.BytesPerSector;

    // Set up FastIo dispatch table for this volume
    FSDeviceObject->DriverObject->FastIoDispatch = &FastIoDispatch;

    // Initialize Volume Context Block VolCB.
    VolCB = (PVolumeContextBlock)FSDeviceObject->DeviceExtension;
    RtlZeroMemory(VolCB, sizeof(VolumeContextBlock));
    ExInitializePushLock(&VolCB->MetadataGate.Value);
    Status = ExInitializeResourceLite(&VolCB->MetadataResource);
    if (!NT_SUCCESS(Status))
    {
        IoDeleteDevice(FSDeviceObject);
        goto Cleanup;
    }
    ExInitializeRundownProtection(&VolCB->FileWrites);
    ExInitializeRundownProtection(&VolCB->PagingWrites);
    ExInitializeRundownProtection(&VolCB->ShutdownFlushes);
    ExInitializeFastMutex(&VolCB->VolumeStateMutex);
    for (Index = 0; Index < NTFS_STREAM_BUCKET_LOCKS; Index++)
        ExInitializeFastMutex(&VolCB->StreamBucketMutex[Index]);
    ExInitializeFastMutex(&VolCB->MissingNameMutex);
    ExInitializeFastMutex(&VolCB->OpenLinkMutex);
    InitializeListHead(&VolCB->IdOpens);
    for (Index = 0; Index < RTL_NUMBER_OF(VolCB->OpenParents); Index++)
        InitializeListHead(&VolCB->OpenParents[Index].Active);
    InitializeListHead(&VolCB->MissingNameList);
    for (Index = 0; Index < NTFS_MISSING_NAME_BUCKETS; Index++)
    {
        InitializeListHead(&VolCB->MissingNameHash[Index]);
        InitializeListHead(&VolCB->MissingNameLeafHash[Index]);
    }
    VolCB->MissingNameCount = 0;
    ExInitializeFastMutex(&VolCB->RecordCacheMutex);
    InitializeListHead(&VolCB->RecordCacheList);
    for (Index = 0; Index < NTFS_RECORD_CACHE_BUCKETS; Index++)
    {
        InitializeListHead(&VolCB->RecordCacheHash[Index]);
        InitializeListHead(&VolCB->RecordIdentityHash[Index]);
    }
    VolCB->RecordCacheCount = 0;
    ExInitializeFastMutex(&VolCB->DirCacheMutex);
    VolCB->CachedDir = NULL;
    VolCB->CachedDirBusy = FALSE;
    VolCB->CachedDirPathLength = 0;
    VolCB->CachedDirGeneration = 0;
    VolCB->DirGeneration = 0;
    ASSERT(((ULONG_PTR)&VolCB->IdleFcbList & (MEMORY_ALLOCATION_ALIGNMENT - 1)) == 0);
    InitializeSListHead(&VolCB->IdleFcbList);
    ExInitializeNPagedLookasideList(&VolCB->StreamLookaside, NtfsAllocateStreamContext, NtfsFreeStreamContext,
                                    POOL_NX_ALLOCATION, sizeof(StreamContextBlock), TAG_NTFS, 0);
    for (Index = 0; Index < NTFS_STREAM_HASH_BUCKETS; Index++)
        InitializeListHead(&VolCB->StreamHash[Index]);
    for (Index = 0; Index < NTFS_LINK_HASH_BUCKETS; Index++)
        InitializeListHead(&VolCB->LinkHash[Index]);
    InitializeListHead(&VolCB->NotifyList);
    FsRtlNotifyInitializeSync(&VolCB->NotifySync);
    NtfsUsnInitializeVolume(VolCB);
    FsRtlInitializeTunnelCache(&VolCB->Tunnel);
    FSDeviceObject->Vpb = Vpb;

    // Give VolCB access to Ntfs Partition object
    VolCB->DiskVolume = DiskVolume;
    NtfsVolumeTrackUse(DiskVolume, TRUE);
    VolCB->BytesPerSector = DiskGeometry.BytesPerSector;
    NtfsTxfInitializeVolume(VolCB);
    if (NtfsTxfVolumeSupported(VolCB))
        FSDeviceObject->Flags |= DO_SUPPORTS_TRANSACTIONS;

    // Set up storage device in VolCB.
    VolCB->StorageDevice = TargetDeviceObject;
    ASSERT(Vpb->RealDevice != NULL);
    Vpb->DeviceObject = FSDeviceObject;
    Vpb->Flags |= VPB_MOUNTED;
    FSDeviceObject->StackSize = VolCB->StorageDevice->StackSize + 1;

    // Tell IO manager we are done initializing.
    WriteULongRelease(&FSDeviceObject->Flags, FSDeviceObject->Flags & ~DO_DEVICE_INITIALIZING);

    // Create file stream object.
    VolCB->StreamFileObject = IoCreateStreamFileObject(NULL,
                                                       VolCB->StorageDevice);

    // Get serial number.
    FSDeviceObject->Vpb->SerialNumber = NtfsVolumeGetSerialNumber(DiskVolume);

    // Get volume label.
    Status = NtfsVolumeGetVolumeLabel(DiskVolume,
                                      FSDeviceObject->Vpb->VolumeLabel,
                                      &FSDeviceObject->Vpb->VolumeLabelLength);

    // Mount volume.
    FsRtlNotifyVolumeEvent(VolCB->StreamFileObject, FSRTL_VOLUME_MOUNT);

    Status = STATUS_SUCCESS;

Cleanup:
    if (!NT_SUCCESS(Status))
    {
        if (DiskVolume)
            NtfsVolumeDestroy(DiskVolume);
        if (Prepared)
            NtfsDiskReleaseKm(TargetDeviceObject);
    }
    return Status;
}


/* MISSING-NAME CACHE *******************************************************/

static
BOOLEAN
NtfsMissingNameMatches(_In_ PNtfsMissingName Entry,
                       _In_ ULONG Hash,
                       _In_reads_(Length) PCWSTR Name,
                       _In_ USHORT Length)
{
    USHORT Index;

    if (Entry->Hash != Hash || Entry->Length != Length)
        return FALSE;

    for (Index = 0; Index < Length; Index++)
    {
        if (Entry->Name[Index] != Name[Index])
            return FALSE;
    }
    return TRUE;
}

/* Directory opens may keep one trailing separator; both spellings name the
 * same file, so they must share one cache entry. */
static
USHORT
NtfsMissingNameLength(_In_reads_(Length) PCWSTR Name,
                      _In_ USHORT Length)
{
    if (Length > 1 && Name[Length - 1] == L'\\')
        return Length - 1;
    return Length;
}

static
USHORT
NtfsMissingNameLeafStart(_In_reads_(Length) PCWSTR Name,
                         _In_ USHORT Length)
{
    USHORT Index = Length;

    while (Index > 0 && Name[Index - 1] != L'\\')
        Index--;
    return Index;
}

/*
 * Repeated lookups of a name that is not there would otherwise walk the
 * directory index every time, so remember the misses.
 */
BOOLEAN
NtfsIsNameKnownMissing(_In_ PVolumeContextBlock VolCB,
                       _In_reads_(Length) PCWSTR Name,
                       _In_ USHORT Length)
{
    ULONG Hash;
    PLIST_ENTRY Entry;
    BOOLEAN Found = FALSE;

    if (!VolCB || !Name || !Length)
        return FALSE;

    if (ReadULongAcquire(&VolCB->MissingNameCount) == 0)
        return FALSE;

    Length = NtfsMissingNameLength(Name, Length);
    Hash = NtfsHashName(Name, Length);
    ExAcquireFastMutex(&VolCB->MissingNameMutex);
    for (Entry = VolCB->MissingNameHash[
             Hash & (NTFS_MISSING_NAME_BUCKETS - 1)].Flink;
         Entry != &VolCB->MissingNameHash[
             Hash & (NTFS_MISSING_NAME_BUCKETS - 1)];
         Entry = Entry->Flink)
    {
        PNtfsMissingName Missing =
            CONTAINING_RECORD(Entry, NtfsMissingName, HashLink);

        if (NtfsMissingNameMatches(Missing, Hash, Name, Length))
        {
            /* Keep the hot names at the front so eviction takes the cold ones. */
            RemoveEntryList(&Missing->Link);
            InsertHeadList(&VolCB->MissingNameList, &Missing->Link);
            Found = TRUE;
            break;
        }
    }
    ExReleaseFastMutex(&VolCB->MissingNameMutex);
    return Found;
}

VOID
NtfsRecordNameMissing(_In_ PVolumeContextBlock VolCB,
                      _In_reads_(Length) PCWSTR Name,
                      _In_ USHORT Length)
{
    ULONG Hash;
    PLIST_ENTRY Entry;
    PNtfsMissingName Missing;

    if (!VolCB || !Name || !Length)
        return;

    Length = NtfsMissingNameLength(Name, Length);
    Missing = (PNtfsMissingName)ExAllocatePoolUninitialized(
        NonPagedPoolNx,
        FIELD_OFFSET(NtfsMissingName, Name) + Length * sizeof(WCHAR),
        TAG_NTFS);
    if (!Missing)
        return;

    Hash = NtfsHashName(Name, Length);
    Missing->Hash = Hash;
    Missing->Length = Length;
    Missing->LeafStart = NtfsMissingNameLeafStart(Name, Length);
    Missing->LeafHash = NtfsHashName(Name + Missing->LeafStart, Length - Missing->LeafStart);
    RtlCopyMemory(Missing->Name, Name, Length * sizeof(WCHAR));

    ExAcquireFastMutex(&VolCB->MissingNameMutex);
    for (Entry = VolCB->MissingNameHash[
             Hash & (NTFS_MISSING_NAME_BUCKETS - 1)].Flink;
         Entry != &VolCB->MissingNameHash[
             Hash & (NTFS_MISSING_NAME_BUCKETS - 1)];
         Entry = Entry->Flink)
    {
        if (NtfsMissingNameMatches(
                CONTAINING_RECORD(Entry, NtfsMissingName, HashLink),
                                   Hash, Name, Length))
        {
            ExReleaseFastMutex(&VolCB->MissingNameMutex);
            ExFreePoolWithTag(Missing, TAG_NTFS);
            return;
        }
    }

    InsertHeadList(&VolCB->MissingNameList, &Missing->Link);
    InsertHeadList(
        &VolCB->MissingNameHash[
            Hash & (NTFS_MISSING_NAME_BUCKETS - 1)],
        &Missing->HashLink);
    InsertHeadList(
        &VolCB->MissingNameLeafHash[
            Missing->LeafHash & (NTFS_MISSING_NAME_BUCKETS - 1)],
        &Missing->LeafLink);
    VolCB->MissingNameCount++;
    while (VolCB->MissingNameCount > NTFS_MAX_MISSING_NAMES)
    {
        PLIST_ENTRY Oldest = RemoveTailList(&VolCB->MissingNameList);
        PNtfsMissingName Evicted =
            CONTAINING_RECORD(Oldest, NtfsMissingName, Link);

        ASSERT(Oldest != &VolCB->MissingNameList);
        RemoveEntryList(&Evicted->HashLink);
        RemoveEntryList(&Evicted->LeafLink);
        VolCB->MissingNameCount--;
        ExFreePoolWithTag(Evicted, TAG_NTFS);
    }
    ExReleaseFastMutex(&VolCB->MissingNameMutex);
}

static
BOOLEAN
NtfsMissingNameLeafMatches(_In_ PNtfsMissingName Entry,
                           _In_ ULONG LeafHash,
                           _In_reads_(LeafLength) PCWSTR Leaf,
                           _In_ USHORT LeafLength)
{
    USHORT Start = Entry->LeafStart;
    USHORT Index;

    if (Entry->LeafHash != LeafHash || Entry->Length - Start != LeafLength)
        return FALSE;

    for (Index = 0; Index < LeafLength; Index++)
    {
        if (RtlUpcaseUnicodeChar(Entry->Name[Start + Index]) !=
            RtlUpcaseUnicodeChar(Leaf[Index]))
        {
            return FALSE;
        }
    }
    return TRUE;
}

VOID
NtfsForgetMissingName(_In_ PVolumeContextBlock VolCB,
                      _In_reads_(Length) PCWSTR Name,
                      _In_ USHORT Length)
{
    PLIST_ENTRY Entry;
    PLIST_ENTRY Next;
    LIST_ENTRY Stale;
    USHORT LeafStart;
    ULONG LeafHash;

    if (!VolCB || !Name || !Length)
        return;

    Length = NtfsMissingNameLength(Name, Length);
    LeafStart = NtfsMissingNameLeafStart(Name, Length);
    LeafHash = NtfsHashName(Name + LeafStart, Length - LeafStart);
    InitializeListHead(&Stale);
    ExAcquireFastMutex(&VolCB->MissingNameMutex);
    for (Entry = VolCB->MissingNameLeafHash[LeafHash & (NTFS_MISSING_NAME_BUCKETS - 1)].Flink;
         Entry != &VolCB->MissingNameLeafHash[LeafHash & (NTFS_MISSING_NAME_BUCKETS - 1)];
         Entry = Next)
    {
        PNtfsMissingName Missing =
            CONTAINING_RECORD(Entry, NtfsMissingName, LeafLink);

        Next = Entry->Flink;
        ASSERT((Missing->LeafHash & (NTFS_MISSING_NAME_BUCKETS - 1)) == (LeafHash & (NTFS_MISSING_NAME_BUCKETS - 1)));
        if (NtfsMissingNameLeafMatches(Missing,
                                       LeafHash,
                                       Name + LeafStart,
                                       Length - LeafStart))
        {
            ASSERT(VolCB->MissingNameCount != 0);
            RemoveEntryList(&Missing->Link);
            RemoveEntryList(&Missing->HashLink);
            RemoveEntryList(&Missing->LeafLink);
            VolCB->MissingNameCount--;
            InsertTailList(&Stale, &Missing->Link);
        }
    }
    ExReleaseFastMutex(&VolCB->MissingNameMutex);

    while (!IsListEmpty(&Stale))
    {
        PNtfsMissingName Missing =
            CONTAINING_RECORD(RemoveHeadList(&Stale), NtfsMissingName, Link);

        ExFreePoolWithTag(Missing, TAG_NTFS);
    }
}

VOID
NtfsForgetAllMissingNames(_In_ PVolumeContextBlock VolCB)
{
    LIST_ENTRY Stale;
    ULONG Index;

    if (!VolCB)
        return;

    InitializeListHead(&Stale);
    ExAcquireFastMutex(&VolCB->MissingNameMutex);
    if (!IsListEmpty(&VolCB->MissingNameList))
    {
        Stale = VolCB->MissingNameList;
        Stale.Flink->Blink = &Stale;
        Stale.Blink->Flink = &Stale;
        InitializeListHead(&VolCB->MissingNameList);
    }
    for (Index = 0; Index < NTFS_MISSING_NAME_BUCKETS; Index++)
    {
        InitializeListHead(&VolCB->MissingNameHash[Index]);
        InitializeListHead(&VolCB->MissingNameLeafHash[Index]);
    }
    VolCB->MissingNameCount = 0;
    ExReleaseFastMutex(&VolCB->MissingNameMutex);

    while (!IsListEmpty(&Stale))
    {
        PLIST_ENTRY Entry = RemoveHeadList(&Stale);

        ExFreePoolWithTag(CONTAINING_RECORD(Entry, NtfsMissingName, Link), TAG_NTFS);
    }
}

/* PARSED RECORD CACHE ******************************************************/

/*
 * Resolving a path parses the directory index and the file record from disk.
 * Handles come and go far faster than the files behind them change, so a
 * record is kept after its last handle closes and handed to the next open of
 * the same name. Entries in use are never freed; eviction only takes idle ones.
 */

static
BOOLEAN
NtfsCachedRecordMatches(_In_ PNtfsCachedRecord Entry,
                        _In_ ULONG Hash,
                        _In_reads_(Length) PCWSTR Name,
                        _In_ USHORT Length)
{
    USHORT Index;

    if (Entry->Hash != Hash || Entry->Length != Length)
        return FALSE;

    for (Index = 0; Index < Length; Index++)
    {
        if (Entry->Name[Index] != Name[Index])
            return FALSE;
    }
    return TRUE;
}

static
BOOLEAN
NtfsCachedRecordMatchesIgnoreCase(_In_ PNtfsCachedRecord Entry,
                                  _In_ ULONG Hash,
                                  _In_reads_(Length) PCWSTR Name,
                                  _In_ USHORT Length)
{
    USHORT Index;

    if (Entry->Hash != Hash || Entry->Length != Length)
        return FALSE;

    for (Index = 0; Index < Length; Index++)
    {
        if (RtlUpcaseUnicodeChar(Entry->Name[Index]) != RtlUpcaseUnicodeChar(Name[Index]))
            return FALSE;
    }
    return TRUE;
}

/* Caller must hold RecordCacheMutex. */
static
PNtfsCachedRecord
NtfsLookupCachedRecordLocked(_In_ PVolumeContextBlock VolCB,
                             _In_ ULONG Hash,
                             _In_reads_(Length) PCWSTR Name,
                             _In_ USHORT Length)
{
    PLIST_ENTRY Bucket = &VolCB->RecordCacheHash[Hash & (NTFS_RECORD_CACHE_BUCKETS - 1)];
    PLIST_ENTRY Entry;

    ASSERT(KeGetCurrentIrql() == APC_LEVEL);

    for (Entry = Bucket->Flink; Entry != Bucket; Entry = Entry->Flink)
    {
        PNtfsCachedRecord Candidate = CONTAINING_RECORD(Entry, NtfsCachedRecord, HashLink);

        if (NtfsCachedRecordMatches(Candidate, Hash, Name, Length))
            return Candidate;
    }
    return NULL;
}

/* Caller must hold RecordCacheMutex. */
static
VOID
NtfsTrimRecordCache(_In_ PVolumeContextBlock VolCB)
{
    PLIST_ENTRY Entry = VolCB->RecordCacheList.Blink;

    while (VolCB->RecordCacheCount > NtfsMaxCachedRecords &&
           Entry != &VolCB->RecordCacheList)
    {
        PNtfsCachedRecord Candidate = CONTAINING_RECORD(Entry, NtfsCachedRecord, Link);
        PLIST_ENTRY Previous = Entry->Blink;

        if (Candidate->InUse == 0)
        {
            RemoveEntryList(&Candidate->Link);
            RemoveEntryList(&Candidate->HashLink);
            RemoveEntryList(&Candidate->IdentityLink);
            VolCB->RecordCacheCount--;
            NtfsFileRecordDestroy(Candidate->Record);
            ExFreePoolWithTag(Candidate, TAG_NTFS);
        }
        Entry = Previous;
    }
}

PNtfsCachedRecord
NtfsAcquireCachedRecord(_In_ PVolumeContextBlock VolCB,
                        _In_reads_(Length) PCWSTR Name,
                        _In_ USHORT Length)
{
    ULONG Hash;
    PNtfsCachedRecord Found;

    if (!VolCB || !Name || !Length)
        return NULL;

    Hash = NtfsHashName(Name, Length);
    ExAcquireFastMutex(&VolCB->RecordCacheMutex);
    Found = NtfsLookupCachedRecordLocked(VolCB, Hash, Name, Length);
    if (Found)
    {
        Found->InUse++;
        RemoveEntryList(&Found->Link);
        InsertHeadList(&VolCB->RecordCacheList, &Found->Link);
    }
    ExReleaseFastMutex(&VolCB->RecordCacheMutex);
    return Found;
}

PNtfsCachedRecord
NtfsCacheRecord(_In_ PVolumeContextBlock VolCB,
                _In_reads_(Length) PCWSTR Name,
                _In_ USHORT Length,
                _In_ PNtfsFileRecord Record)
{
    ULONG Hash;
    PNtfsCachedRecord New;
    PNtfsCachedRecord Found;
    ULONGLONG FileReference;
    PLIST_ENTRY Bucket;
    PLIST_ENTRY Entry;

    if (!VolCB || !Name || !Length || !Record)
        return NULL;

    /*
     * Directory records go stale: index edits rewrite them through the
     * library's own instances, which this cache cannot see. Serving a stale
     * parse of INDEX_ROOT corrupts every later directory load, so only
     * ordinary file records are kept.
     */
    if (NtfsFileRecordGetHeader(Record)->Flags & FR_IS_DIRECTORY)
        return NULL;

    FileReference = NtfsFileRecordGetReference(Record);
    Bucket = &VolCB->RecordIdentityHash[NtfsFileRecordGetNumber(Record) & (NTFS_RECORD_CACHE_BUCKETS - 1)];
    ExAcquireFastMutex(&VolCB->RecordCacheMutex);
    for (Entry = Bucket->Flink; Entry != Bucket; Entry = Entry->Flink)
    {
        Found = CONTAINING_RECORD(Entry, NtfsCachedRecord, IdentityLink);
        if (Found->FileReference == FileReference)
        {
            Found->InUse++;
            ExReleaseFastMutex(&VolCB->RecordCacheMutex);
            return Found;
        }
    }

    New = (PNtfsCachedRecord)ExAllocatePoolUninitialized(
        NonPagedPoolNx,
        FIELD_OFFSET(NtfsCachedRecord, Name) + Length * sizeof(WCHAR),
        TAG_NTFS);
    if (!New)
    {
        ExReleaseFastMutex(&VolCB->RecordCacheMutex);
        return NULL;
    }

    Hash = NtfsHashName(Name, Length);
    New->Hash = Hash;
    New->Length = Length;
    New->InUse = 1;
    New->Evicted = FALSE;
    New->Record = Record;
    New->FileReference = FileReference;
    RtlCopyMemory(New->Name, Name, Length * sizeof(WCHAR));

    InsertHeadList(Bucket, &New->IdentityLink);
    InsertHeadList(&VolCB->RecordCacheList, &New->Link);
    InsertHeadList(
        &VolCB->RecordCacheHash[
            Hash & (NTFS_RECORD_CACHE_BUCKETS - 1)],
        &New->HashLink);
    VolCB->RecordCacheCount++;
    NtfsTrimRecordCache(VolCB);
    ExReleaseFastMutex(&VolCB->RecordCacheMutex);
    return New;
}

VOID
NtfsReleaseCachedRecord(_In_ PVolumeContextBlock VolCB,
                        _In_ PNtfsCachedRecord Entry)
{
    BOOLEAN Destroy = FALSE;

    if (!VolCB || !Entry)
        return;

    ExAcquireFastMutex(&VolCB->RecordCacheMutex);
    Entry->InUse--;
    /* An evicted entry is off the list already and only waited on its users. */
    if (Entry->Evicted && Entry->InUse == 0)
    {
        if (!IsListEmpty(&Entry->IdentityLink))
            RemoveEntryList(&Entry->IdentityLink);
        Destroy = TRUE;
    }
    ExReleaseFastMutex(&VolCB->RecordCacheMutex);

    if (Destroy)
    {
        if (Entry->Record)
            NtfsFileRecordDestroy(Entry->Record);
        ExFreePoolWithTag(Entry, TAG_NTFS);
    }
}

VOID
NtfsEvictCachedRecord(_In_ PVolumeContextBlock VolCB,
                      _In_reads_(Length) PCWSTR Name,
                      _In_ USHORT Length,
                      _In_ BOOLEAN RecordAlreadyFreed)
{
    ULONG Hash;
    PLIST_ENTRY Entry;
    PLIST_ENTRY Next;
    LIST_ENTRY DoomedList;

    if (!VolCB || !Name || !Length)
        return;

    InitializeListHead(&DoomedList);
    Hash = NtfsHashName(Name, Length);
    ExAcquireFastMutex(&VolCB->RecordCacheMutex);
    /*
     * Every entry under this name goes, not just the first one found. The
     * name is about to stop resolving, and one entry left behind would keep
     * answering opens for a file that no longer exists.
     */
    for (Entry = VolCB->RecordCacheHash[
             Hash & (NTFS_RECORD_CACHE_BUCKETS - 1)].Flink;
         Entry != &VolCB->RecordCacheHash[
             Hash & (NTFS_RECORD_CACHE_BUCKETS - 1)];
         Entry = Next)
    {
        PNtfsCachedRecord Candidate =
            CONTAINING_RECORD(Entry, NtfsCachedRecord, HashLink);

        Next = Entry->Flink;
        if (NtfsCachedRecordMatchesIgnoreCase(Candidate, Hash, Name, Length))
        {
            RemoveEntryList(&Candidate->Link);
            RemoveEntryList(&Candidate->HashLink);
            VolCB->RecordCacheCount--;
            Candidate->Evicted = TRUE;
            if (RecordAlreadyFreed)
            {
                RemoveEntryList(&Candidate->IdentityLink);
                InitializeListHead(&Candidate->IdentityLink);
            }
            if (Candidate->InUse == 0)
            {
                if (!IsListEmpty(&Candidate->IdentityLink))
                    RemoveEntryList(&Candidate->IdentityLink);
                InsertTailList(&DoomedList, &Candidate->Link);
            }
        }
    }
    ExReleaseFastMutex(&VolCB->RecordCacheMutex);

    while (!IsListEmpty(&DoomedList))
    {
        PNtfsCachedRecord Doomed = CONTAINING_RECORD(RemoveHeadList(&DoomedList), NtfsCachedRecord, Link);

        if (Doomed->Record)
            NtfsFileRecordDestroy(Doomed->Record);
        ExFreePoolWithTag(Doomed, TAG_NTFS);
    }
}

VOID
NtfsEvictCachedRecordsOfFile(_In_ PVolumeContextBlock VolCB,
                             _In_ ULONGLONG FileReference)
{
    ULONGLONG RecordNumber = FileReference & 0xFFFFFFFFFFFFULL;
    PLIST_ENTRY Bucket;
    PLIST_ENTRY Entry;
    PLIST_ENTRY Next;
    LIST_ENTRY DoomedList;

    if (!VolCB)
        return;

    InitializeListHead(&DoomedList);
    Bucket = &VolCB->RecordIdentityHash[RecordNumber & (NTFS_RECORD_CACHE_BUCKETS - 1)];
    ExAcquireFastMutex(&VolCB->RecordCacheMutex);
    for (Entry = Bucket->Flink; Entry != Bucket; Entry = Next)
    {
        PNtfsCachedRecord Candidate = CONTAINING_RECORD(Entry, NtfsCachedRecord, IdentityLink);

        Next = Entry->Flink;
        if ((Candidate->FileReference & 0xFFFFFFFFFFFFULL) != RecordNumber)
            continue;
        ASSERT(Candidate->InUse >= 0);
        RemoveEntryList(&Candidate->IdentityLink);
        InitializeListHead(&Candidate->IdentityLink);
        if (Candidate->Evicted)
            continue;
        ASSERT(VolCB->RecordCacheCount > 0);
        RemoveEntryList(&Candidate->Link);
        RemoveEntryList(&Candidate->HashLink);
        VolCB->RecordCacheCount--;
        Candidate->Evicted = TRUE;
        if (Candidate->InUse == 0)
            InsertTailList(&DoomedList, &Candidate->Link);
    }
    ExReleaseFastMutex(&VolCB->RecordCacheMutex);

    while (!IsListEmpty(&DoomedList))
    {
        PNtfsCachedRecord Doomed = CONTAINING_RECORD(RemoveHeadList(&DoomedList), NtfsCachedRecord, Link);

        if (Doomed->Record)
            NtfsFileRecordDestroy(Doomed->Record);
        ExFreePoolWithTag(Doomed, TAG_NTFS);
    }
}

PWCHAR
NtfsCopyCachedRecordName(_In_ PVolumeContextBlock VolCB,
                         _In_ ULONGLONG FileReference,
                         _Out_ PUSHORT Length)
{
    PLIST_ENTRY Bucket = &VolCB->RecordIdentityHash[(FileReference & 0xFFFFFFFFFFFFULL) & (NTFS_RECORD_CACHE_BUCKETS - 1)];
    PLIST_ENTRY Entry;
    PWCHAR Name = NULL;

    *Length = 0;
    ExAcquireFastMutex(&VolCB->RecordCacheMutex);
    for (Entry = Bucket->Flink; Entry != Bucket; Entry = Entry->Flink)
    {
        PNtfsCachedRecord Found = CONTAINING_RECORD(Entry, NtfsCachedRecord, IdentityLink);

        if (Found->FileReference != FileReference || Found->Evicted)
            continue;
        Name = ExAllocatePoolWithTag(PagedPool, (Found->Length + 1) * sizeof(WCHAR), TAG_NTFS);
        if (Name)
        {
            RtlCopyMemory(Name, Found->Name, Found->Length * sizeof(WCHAR));
            Name[Found->Length] = UNICODE_NULL;
            *Length = Found->Length;
        }
        break;
    }
    ExReleaseFastMutex(&VolCB->RecordCacheMutex);
    return Name;
}

VOID
NtfsEvictAllCachedRecords(_In_ PVolumeContextBlock VolCB)
{
    PLIST_ENTRY Entry;
    PLIST_ENTRY Next;
    LIST_ENTRY DoomedList;

    if (!VolCB)
        return;

    InitializeListHead(&DoomedList);
    ExAcquireFastMutex(&VolCB->RecordCacheMutex);
    for (Entry = VolCB->RecordCacheList.Flink; Entry != &VolCB->RecordCacheList; Entry = Next)
    {
        PNtfsCachedRecord Candidate = CONTAINING_RECORD(Entry, NtfsCachedRecord, Link);

        Next = Entry->Flink;
        ASSERT(!Candidate->Evicted);
        ASSERT(VolCB->RecordCacheCount > 0);
        RemoveEntryList(&Candidate->Link);
        RemoveEntryList(&Candidate->HashLink);
        VolCB->RecordCacheCount--;
        Candidate->Evicted = TRUE;
        if (Candidate->InUse == 0)
        {
            if (!IsListEmpty(&Candidate->IdentityLink))
                RemoveEntryList(&Candidate->IdentityLink);
            InsertTailList(&DoomedList, &Candidate->Link);
        }
    }
    ASSERT(VolCB->RecordCacheCount == 0);
    ExReleaseFastMutex(&VolCB->RecordCacheMutex);

    while (!IsListEmpty(&DoomedList))
    {
        PNtfsCachedRecord Doomed = CONTAINING_RECORD(RemoveHeadList(&DoomedList), NtfsCachedRecord, Link);

        if (Doomed->Record)
            NtfsFileRecordDestroy(Doomed->Record);
        ExFreePoolWithTag(Doomed, TAG_NTFS);
    }
}
