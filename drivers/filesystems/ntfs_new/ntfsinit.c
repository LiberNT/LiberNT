/*
 * PROJECT:     ReactOS Kernel
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     Source file for the ntfs_new entry point
 * COPYRIGHT:   Copyright 2024 Justin Miller <justin.miller@reactos.org>
 *              Copyright 2024 Carl J. Bialorucki <carl.bialorucki@reactos.org>
 */

#include "ntfspch.h"

/* GLOBALS *****************************************************************/

#ifdef ALLOC_PRAGMA
#pragma alloc_text(INIT, DriverEntry)
#pragma alloc_text(PAGE, NtfsUnload)
#pragma alloc_text(PAGE, NtfsFsdCleanup)
#pragma alloc_text(PAGE, NtfsFsdLockControl)
#pragma alloc_text(PAGE, NtfsFsdDeviceControl)
#pragma alloc_text(PAGE, NtfsFsdShutdown)
#endif

PDEVICE_OBJECT NtfsDiskFileSystemDeviceObject;

#define TAG_IRP_CTXT 'iftN'
#define TAG_ATT_CTXT 'aftN'
#define TAG_FILE_REC 'rftN'
#define TAG_FCB 'FftN'

CACHE_MANAGER_CALLBACKS CacheMgrCallbacks;
FAST_IO_DISPATCH FastIoDispatch;
NPAGED_LOOKASIDE_LIST IrpContextLookasideList;
NPAGED_LOOKASIDE_LIST FcbLookasideList;
NPAGED_LOOKASIDE_LIST AttrCtxtLookasideList;
PDRIVER_OBJECT NtfsDriverObject;
ULONG NtfsMaxCachedRecords = NTFS_MAX_CACHED_RECORDS;
static PDRIVER_DISPATCH NtfsFsdDispatchTable[IRP_MJ_MAXIMUM_FUNCTION + 1];
/* FUNCTIONS ****************************************************************/
static
BOOLEAN
NtfsControlDeviceRefuses(_In_ PIO_STACK_LOCATION IrpSp,
                         _Out_ PNTSTATUS Status)
{
    switch (IrpSp->MajorFunction)
    {
        case IRP_MJ_CREATE:
        case IRP_MJ_CLEANUP:
        case IRP_MJ_CLOSE:
        case IRP_MJ_SHUTDOWN:
        case IRP_MJ_PNP:
        case IRP_MJ_QUERY_SECURITY:
        case IRP_MJ_SET_SECURITY:
            return FALSE;
        case IRP_MJ_FILE_SYSTEM_CONTROL:
            if (IrpSp->MinorFunction != IRP_MN_USER_FS_REQUEST)
                return FALSE;
            *Status = STATUS_INVALID_DEVICE_REQUEST;
            return TRUE;
        case IRP_MJ_DEVICE_CONTROL:
        case IRP_MJ_LOCK_CONTROL:
            *Status = STATUS_INVALID_PARAMETER;
            return TRUE;
        default:
            *Status = STATUS_INVALID_DEVICE_REQUEST;
            return TRUE;
    }
}

static
NTSTATUS
NTAPI
NtfsFsdDispatch(_In_ PDEVICE_OBJECT VolumeDeviceObject,
                _Inout_ PIRP Irp)
{
    PIO_STACK_LOCATION IrpSp = IoGetCurrentIrpStackLocation(Irp);
    UCHAR MajorFunction = IrpSp->MajorFunction;
    NTSTATUS Status;

    ASSERT(MajorFunction <= IRP_MJ_MAXIMUM_FUNCTION);
    if (VolumeDeviceObject == NtfsDiskFileSystemDeviceObject &&
        NtfsControlDeviceRefuses(IrpSp, &Status))
    {
        ASSERT(!NT_SUCCESS(Status));
        Irp->IoStatus.Status = Status;
        Irp->IoStatus.Information = 0;
        IoCompleteRequest(Irp, IO_NO_INCREMENT);
        return Status;
    }

    FsRtlEnterFileSystem();
    Status = NtfsFsdDispatchTable[MajorFunction](VolumeDeviceObject, Irp);
    FsRtlExitFileSystem();

    return Status;
}

static
NTSTATUS
NTAPI
NtfsPreAcquireForSectionSynchronization(
    _In_ PFS_FILTER_CALLBACK_DATA Data,
    _Out_ PVOID *CompletionContext)
{
    PVolumeContextBlock VolCB = (PVolumeContextBlock)Data->DeviceObject->DeviceExtension;
    PFileContextBlock FileCB = NtfsGetFileContext(Data->FileObject);
    ULONG Writers;

    UNREFERENCED_PARAMETER(CompletionContext);
    ASSERT(Data->Operation == FS_FILTER_ACQUIRE_FOR_SECTION_SYNCHRONIZATION);
    if (!FileCB)
        return STATUS_SUCCESS;

    KeEnterCriticalRegion();
    ExAcquireResourceExclusiveLite(NtfsGetMainResource(FileCB), TRUE);
    if (!FileCB->StreamCB || Data->Parameters.AcquireForSectionSynchronization.SyncType != SyncTypeCreateSection)
        return STATUS_FSFILTER_OP_COMPLETED_SUCCESSFULLY;

    NtfsLockStreamBucket(VolCB, FileCB->StreamCB->FileReference);
    Writers = FileCB->StreamCB->ShareAccess.Writers;
    NtfsUnlockStreamBucket(VolCB, FileCB->StreamCB->FileReference);
    return Writers ? STATUS_FILE_LOCKED_WITH_WRITERS : STATUS_FILE_LOCKED_WITH_ONLY_READERS;
}

NTSTATUS
NTAPI
DriverEntry(_In_ PDRIVER_OBJECT DriverObject,
            _In_ PUNICODE_STRING RegistryPath)
{
    NTSTATUS Status;
    UNICODE_STRING UnicodeString;
    FS_FILTER_CALLBACKS FilterCallbacks;
    ULONG Index;
    NtfsDriverObject = DriverObject;
    UNREFERENCED_PARAMETER(RegistryPath);
    switch (MmQuerySystemSize())
    {
        case MmSmallSystem:
            NtfsMaxCachedRecords = NTFS_MAX_CACHED_RECORDS;
            break;
        case MmMediumSystem:
            NtfsMaxCachedRecords = 4 * NTFS_MAX_CACHED_RECORDS;
            break;
        case MmLargeSystem:
        default:
            NtfsMaxCachedRecords = 16 * NTFS_MAX_CACHED_RECORDS;
            break;
    }
    RtlInitUnicodeString(&UnicodeString, L"\\Ntfs");
    Status = IoCreateDevice(DriverObject,
                            0,
                            &UnicodeString,
                            FILE_DEVICE_DISK_FILE_SYSTEM,
                            0,
                            FALSE,
                            &NtfsDiskFileSystemDeviceObject);
    if (!NT_SUCCESS( Status )) {
        DPRINT("NtfsDriverEntry: Failed with Status %X\n", Status);
        return Status;
    }
    DriverObject->DriverUnload = NtfsUnload;

    DriverObject->MajorFunction[IRP_MJ_CREATE]                   = NtfsFsdCreate;
    DriverObject->MajorFunction[IRP_MJ_CLOSE]                    = NtfsFsdClose;
    DriverObject->MajorFunction[IRP_MJ_READ]                     = NtfsFsdRead;
    DriverObject->MajorFunction[IRP_MJ_WRITE]                    = NtfsFsdWrite;
    DriverObject->MajorFunction[IRP_MJ_QUERY_INFORMATION]        = NtfsFsdQueryInformation;
    DriverObject->MajorFunction[IRP_MJ_SET_INFORMATION]          = NtfsFsdSetInformation;
    DriverObject->MajorFunction[IRP_MJ_QUERY_EA]                 = NtfsFsdQueryEa;
    DriverObject->MajorFunction[IRP_MJ_SET_EA]                   = NtfsFsdSetEa;
    DriverObject->MajorFunction[IRP_MJ_QUERY_SECURITY]           = NtfsFsdQuerySecurity;
    DriverObject->MajorFunction[IRP_MJ_SET_SECURITY]             = NtfsFsdSetSecurity;
    DriverObject->MajorFunction[IRP_MJ_FLUSH_BUFFERS]            = NtfsFsdFlushBuffers;
    DriverObject->MajorFunction[IRP_MJ_QUERY_VOLUME_INFORMATION] = NtfsFsdQueryVolumeInformation;
    DriverObject->MajorFunction[IRP_MJ_SET_VOLUME_INFORMATION]   = NtfsFsdSetVolumeInformation;
    DriverObject->MajorFunction[IRP_MJ_CLEANUP]                  = NtfsFsdCleanup;
    DriverObject->MajorFunction[IRP_MJ_DIRECTORY_CONTROL]        = NtfsFsdDirectoryControl;
    DriverObject->MajorFunction[IRP_MJ_FILE_SYSTEM_CONTROL]      = NtfsFsdFileSystemControl;
    DriverObject->MajorFunction[IRP_MJ_LOCK_CONTROL]             = NtfsFsdLockControl;
    DriverObject->MajorFunction[IRP_MJ_DEVICE_CONTROL]           = NtfsFsdDeviceControl;
    DriverObject->MajorFunction[IRP_MJ_SHUTDOWN]                 = NtfsFsdShutdown;
    DriverObject->MajorFunction[IRP_MJ_PNP]                      = NtfsFsdPnp;

    for (Index = 0; Index <= IRP_MJ_MAXIMUM_FUNCTION; Index++)
    {
        NtfsFsdDispatchTable[Index] = DriverObject->MajorFunction[Index];
        DriverObject->MajorFunction[Index] = NtfsFsdDispatch;
    }

    // Do not set DO_DIRECT_IO/DO_BUFFERED_IO flags on the FS control device
    // The I/O manager and Cache Manager will decide buffering for file I/O

    // Initialize FastIo dispatch table
    RtlZeroMemory(&FastIoDispatch, sizeof(FAST_IO_DISPATCH));
    FastIoDispatch.SizeOfFastIoDispatch = sizeof(FAST_IO_DISPATCH);
    FastIoDispatch.FastIoCheckIfPossible = NtfsFastIoCheckIfPossible;
    // Defer to CopyRead/CopyWrite if we later support it, for now return FALSE
    FastIoDispatch.FastIoRead = NtfsFastIoRead;
    FastIoDispatch.FastIoWrite = NtfsFastIoWrite;
    FastIoDispatch.FastIoQueryBasicInfo = NtfsFastIoQueryBasicInfo;
    FastIoDispatch.FastIoQueryStandardInfo = NtfsFastIoQueryStandardInfo;
    FastIoDispatch.FastIoQueryNetworkOpenInfo = NtfsFastIoQueryNetworkOpenInfo;
    FastIoDispatch.AcquireFileForNtCreateSection = (PFAST_IO_ACQUIRE_FILE)NtfsFastIoAcquireFileForNtCreateSection;
    FastIoDispatch.ReleaseFileForNtCreateSection = (PFAST_IO_RELEASE_FILE)NtfsFastIoReleaseFileForNtCreateSection;
    FastIoDispatch.FastIoDetachDevice = (PFAST_IO_DETACH_DEVICE)NtfsFastIoDetachDevice;
    FastIoDispatch.FastIoQueryOpen = NtfsFastIoQueryOpen;

    // Register Fast I/O dispatch at driver level so all created FS device objects inherit it
    DriverObject->FastIoDispatch = &FastIoDispatch;

    RtlZeroMemory(&FilterCallbacks, sizeof(FilterCallbacks));
    FilterCallbacks.SizeOfFsFilterCallbacks = sizeof(FilterCallbacks);
    FilterCallbacks.PreAcquireForSectionSynchronization = NtfsPreAcquireForSectionSynchronization;
    Status = FsRtlRegisterFileSystemFilterCallbacks(DriverObject, &FilterCallbacks);
    if (!NT_SUCCESS(Status))
    {
        IoDeleteDevice(NtfsDiskFileSystemDeviceObject);
        return Status;
    }

    // Get global driver settings from registry
    GetGlobalSettingsFromRegistry();

    // Register file system
    IoRegisterFileSystem(NtfsDiskFileSystemDeviceObject);
    ObReferenceObject(NtfsDiskFileSystemDeviceObject);

    return STATUS_SUCCESS;
}

_Function_class_(IRP_MJ_LOCK_CONTROL)
_Function_class_(DRIVER_DISPATCH)
NTSTATUS
NTAPI
NtfsFsdLockControl(_In_ PDEVICE_OBJECT VolumeDeviceObject,
                   _Inout_ PIRP Irp)
{
    /* Overview:
     * Handles lock and unlock requests.
     * See: https://learn.microsoft.com/en-us/windows-hardware/drivers/ifs/irp-mj-lock-control
     */
    PIO_STACK_LOCATION IrpSp = IoGetCurrentIrpStackLocation(Irp);
    PFileContextBlock FileCB = NtfsGetFileContext(IrpSp->FileObject);

    if (!FileCB || !FileCB->StreamCB)
    {
        Irp->IoStatus.Status = STATUS_INVALID_PARAMETER;
        Irp->IoStatus.Information = 0;
        IoCompleteRequest(Irp, IO_DISK_INCREMENT);
        return STATUS_INVALID_PARAMETER;
    }

    /* The lock package owns the request from here, including completing it. */
    return FsRtlProcessFileLock(&FileCB->StreamCB->FileLock, Irp, NULL);
}

_Function_class_(IRP_MJ_DEVICE_CONTROL)
_Function_class_(DRIVER_DISPATCH)
NTSTATUS
NTAPI
NtfsFsdDeviceControl(_In_ PDEVICE_OBJECT VolumeDeviceObject,
                     _Inout_ PIRP Irp)
{
    /* Overview:
     * Determine if volume is open.
     * If it is, pass the IRP to the appropriate storage driver.
     * If not, fail the IRP.
     * See: https://learn.microsoft.com/en-us/windows-hardware/drivers/ifs/irp-mj-device-control
     */

    // Shamelessly ripped from the old driver.

    PVolumeContextBlock DeviceExt;
    PFILE_OBJECT FileObject;
    PFileContextBlock FileCB;

    /* The control device has no storage device to forward to */
    if (VolumeDeviceObject == NtfsDiskFileSystemDeviceObject)
    {
        Irp->IoStatus.Status = STATUS_INVALID_DEVICE_REQUEST;
        Irp->IoStatus.Information = 0;
        IoCompleteRequest(Irp, IO_NO_INCREMENT);
        return STATUS_INVALID_DEVICE_REQUEST;
    }

    FileObject = IoGetCurrentIrpStackLocation(Irp)->FileObject;
    if (VolumeDeviceObject != NtfsDiskFileSystemDeviceObject && FileObject)
    {
        FileCB = NtfsGetFileContext(FileObject);
        if (!FileCB || !FileCB->IsVolumeOpen)
        {
            Irp->IoStatus.Status = STATUS_INVALID_PARAMETER;
            Irp->IoStatus.Information = 0;
            IoCompleteRequest(Irp, IO_NO_INCREMENT);
            return STATUS_INVALID_PARAMETER;
        }
    }

    DeviceExt = (PVolumeContextBlock)(VolumeDeviceObject->DeviceExtension);

    if (ReadBooleanAcquire(&DeviceExt->DeviceRemoved))
    {
        Irp->IoStatus.Status = STATUS_VOLUME_DISMOUNTED;
        Irp->IoStatus.Information = 0;
        IoCompleteRequest(Irp, IO_NO_INCREMENT);
        return STATUS_VOLUME_DISMOUNTED;
    }

    if (VolumeDeviceObject != NtfsDiskFileSystemDeviceObject &&
        IoGetCurrentIrpStackLocation(Irp)->Parameters.DeviceIoControl.IoControlCode ==
            IOCTL_VOLSNAP_FLUSH_AND_HOLD_WRITES)
    {
        NTSTATUS Status;

        KeEnterCriticalRegion();
        NtfsAcquireMetadata(DeviceExt);
        Status = NtfsDiskFlushVolumeKm(DeviceExt->StorageDevice);
        if (!NT_SUCCESS(Status))
            Irp->IoStatus.Information = 0;
        else if (IoForwardIrpSynchronously(DeviceExt->StorageDevice, Irp))
            Status = Irp->IoStatus.Status;
        else
            Status = STATUS_UNSUCCESSFUL;
        NtfsReleaseMetadata(DeviceExt);
        KeLeaveCriticalRegion();

        Irp->IoStatus.Status = Status;
        IoCompleteRequest(Irp, IO_NO_INCREMENT);
        return Status;
    }

    IoSkipCurrentIrpStackLocation(Irp);

    /* Lower driver will complete - we don't have to */
    // IrpContext->Flags &= ~IRPCONTEXT_COMPLETE;

    return IoCallDriver(DeviceExt->StorageDevice, Irp);
}

static
NTSTATUS
NtfsShutdownVolume(_In_ PDEVICE_OBJECT Device)
{
    PVolumeContextBlock VolCB;
    NTSTATUS Status, MediaStatus;

    ASSERT(Device != NtfsDiskFileSystemDeviceObject);
    if (FlagOn(ReadULongAcquire(&Device->Flags), DO_DEVICE_INITIALIZING))
        return STATUS_SUCCESS;

    VolCB = Device->DeviceExtension;
    ASSERT(VolCB != NULL);
    KeEnterCriticalRegion();
    if (ReadBooleanAcquire(&VolCB->Dismounted) ||
        !ExAcquireRundownProtection(&VolCB->ShutdownFlushes))
    {
        KeLeaveCriticalRegion();
        return STATUS_SUCCESS;
    }
    if (!ExAcquireRundownProtection(&VolCB->FileWrites))
    {
        Status = STATUS_DEVICE_BUSY;
        goto ReleaseShutdown;
    }

    ASSERT(VolCB->StorageDevice != NULL);
    Status = NtfsFlushVolume(VolCB, FALSE);
    if (NT_SUCCESS(Status))
        Status = NtfsSettleVolume(VolCB);
    if (Status != STATUS_VOLUME_DISMOUNTED && !ReadBooleanAcquire(&VolCB->DeviceRemoved))
    {
        if (!NT_SUCCESS(Status))
            NtfsDiskFlushVolumeKm(VolCB->StorageDevice);
        if (!ReadBooleanAcquire(&VolCB->DeviceRemoved))
        {
            MediaStatus = NtfsDiskFlushMediaKm(VolCB->StorageDevice);
            if (NT_SUCCESS(Status))
                Status = MediaStatus;
        }
    }
    if (NT_SUCCESS(Status) && ReadBooleanAcquire(&VolCB->DeviceRemoved))
        Status = STATUS_VOLUME_DISMOUNTED;
    ExReleaseRundownProtection(&VolCB->FileWrites);

ReleaseShutdown:
    ExReleaseRundownProtection(&VolCB->ShutdownFlushes);
    KeLeaveCriticalRegion();
    return Status;
}

static
NTSTATUS
NtfsShutdownVolumes(VOID)
{
    PDEVICE_OBJECT *Devices = NULL;
    ULONG Count, Index, Bytes = 0;
    enum { MaxEnumerationRetries = 6 };
    ULONG Retries = 0;
    NTSTATUS Status;

    for (;;)
    {
        Status = IoEnumerateDeviceObjectList(NtfsDriverObject, Devices, Bytes, &Count);
        if (NT_SUCCESS(Status))
            break;
        if (Devices)
        {
            if (Status == STATUS_BUFFER_TOO_SMALL)
            {
                ASSERT(Count > Bytes / sizeof(*Devices));
                for (Index = 0; Index < Bytes / sizeof(*Devices); Index++)
                    ObDereferenceObject(Devices[Index]);
            }
            ExFreePoolWithTag((PVOID)Devices, TAG_NTFS);
            if (Retries == MaxEnumerationRetries)
                goto Failed;
            Retries++;
        }
        if (Status != STATUS_BUFFER_TOO_SMALL || Count > MAXULONG / sizeof(*Devices))
            goto Failed;
        Bytes = Count * sizeof(*Devices);
        Devices = (PDEVICE_OBJECT *)ExAllocatePoolWithTag(NonPagedPoolNx, Bytes, TAG_NTFS);
        if (!Devices)
        {
            Status = STATUS_INSUFFICIENT_RESOURCES;
            goto Failed;
        }
    }

    if (!Devices)
    {
        ASSERT(Count == 0);
        return STATUS_SUCCESS;
    }
    ASSERT(Count <= Bytes / sizeof(*Devices));
    for (Index = 0; Index < Count; Index++)
    {
        PDEVICE_OBJECT Device = Devices[Index];
        if (Device != NtfsDiskFileSystemDeviceObject)
        {
            NTSTATUS One = NtfsShutdownVolume(Device);
            if (!NT_SUCCESS(One) && NT_SUCCESS(Status))
                Status = One;
        }
        ObDereferenceObject(Device);
    }
    ExFreePoolWithTag((PVOID)Devices, TAG_NTFS);
    return Status;

Failed:
    NtfsDiskFlushKm();
    return Status;
}

_Function_class_(IRP_MJ_SHUTDOWN)
_Function_class_(DRIVER_DISPATCH)
NTSTATUS
NTAPI
NtfsFsdShutdown (_In_ PDEVICE_OBJECT VolumeDeviceObject,
                 _Inout_ PIRP Irp)
{
    /* Files still open keep their size in memory until cleanup; shutdown is the last chance to record it */
    NTSTATUS Status = (VolumeDeviceObject != NtfsDiskFileSystemDeviceObject)
        ? NtfsShutdownVolume(VolumeDeviceObject)
        : NtfsShutdownVolumes();

    /* Overview:
     * Occurs when the system is being shutdown.
     * Do any cleanup needed and return STATUS_SUCCESS.
     * See: https://learn.microsoft.com/en-us/windows-hardware/drivers/ifs/irp-mj-shutdown
     */
    Irp->IoStatus.Status = Status;
    Irp->IoStatus.Information = 0;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return Status;
}

_Function_class_(DRIVER_UNLOAD)
VOID
NTAPI
NtfsUnload(_In_ _Unreferenced_parameter_ PDRIVER_OBJECT DriverObject)
{
    UNREFERENCED_PARAMETER(DriverObject);
    NtfsDiskUnloadKm();
    ObDereferenceObject(NtfsDiskFileSystemDeviceObject);
}

static
NTSTATUS
NtfsPrepareFileDeletion(_In_ PVolumeContextBlock VolCB,
                         _In_ PStreamContextBlock FileStream,
                         _In_ BOOLEAN WholeFile,
                         _Out_ PStreamContextBlock** DeleteStreams,
                         _Out_ PSIZE_T DeleteStreamCount)
{
    PLIST_ENTRY Entry;
    PLIST_ENTRY Bucket = NtfsStreamHashBucket(VolCB, FileStream->FileReference);
    PStreamContextBlock* Streams;
    SIZE_T Count = 0;
    SIZE_T Index = 0;
    BOOLEAN OpenHandles = FALSE;

    *DeleteStreams = NULL;
    *DeleteStreamCount = 0;
    NtfsLockStreamBucket(VolCB, FileStream->FileReference);
    for (Entry = Bucket->Flink; Entry != Bucket; Entry = Entry->Flink)
    {
        PStreamContextBlock Stream = CONTAINING_RECORD(Entry, StreamContextBlock, HashEntry);

        if (Stream == FileStream ||
            (WholeFile && Stream->FileReference == FileStream->FileReference))
        {
            Count++;
            OpenHandles |= Stream->UncleanCount != 0;
        }
    }
    if (OpenHandles)
    {
        for (Entry = Bucket->Flink; Entry != Bucket; Entry = Entry->Flink)
        {
            PStreamContextBlock Stream = CONTAINING_RECORD(Entry, StreamContextBlock, HashEntry);

            if (Stream == FileStream ||
                (WholeFile && Stream->FileReference == FileStream->FileReference))
                Stream->DeletePending = TRUE;
        }
        NtfsUnlockStreamBucket(VolCB, FileStream->FileReference);
        return STATUS_PENDING;
    }
    if (Count > MAXULONG_PTR / sizeof(*Streams))
    {
        NtfsUnlockStreamBucket(VolCB, FileStream->FileReference);
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    Streams = ExAllocatePoolWithTag(PagedPool, Count * sizeof(*Streams), TAG_NTFS);
    if (!Streams)
    {
        NtfsUnlockStreamBucket(VolCB, FileStream->FileReference);
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    for (Entry = Bucket->Flink; Entry != Bucket; Entry = Entry->Flink)
    {
        PStreamContextBlock Stream = CONTAINING_RECORD(Entry, StreamContextBlock, HashEntry);

        if (Stream == FileStream ||
            (WholeFile && Stream->FileReference == FileStream->FileReference))
        {
            Stream->DeletePending = TRUE;
            Stream->ReferenceCount++;
            Streams[Index++] = Stream;
        }
    }
    NtfsUnlockStreamBucket(VolCB, FileStream->FileReference);
    ASSERT(Index == Count);
    *DeleteStreams = Streams;
    *DeleteStreamCount = Count;
    return STATUS_SUCCESS;
}

static
VOID
NtfsDetachDeletedLink(_In_ PNTFS_NATIVE_LCB Lcb)
{
    PNTFS_LCB_ENTRY LinkEntry = CONTAINING_RECORD(Lcb, NTFS_LCB_ENTRY, Lcb);

    RemoveEntryList(&Lcb->ParentEntry);
    InitializeListHead(&Lcb->ParentEntry);
    RemoveEntryList(&LinkEntry->HashEntry);
    InitializeListHead(&LinkEntry->HashEntry);
}

static
VOID
NtfsUnlinkOpenFile(_In_ PVolumeContextBlock VolCB,
                   _In_ PFileContextBlock FileCB,
                   _In_ PStreamContextBlock BaseStream,
                   _In_reads_(DeletePathLength) PWCHAR DeletePath,
                   _In_ ULONG DeletePathLength,
                   _In_ BOOLEAN IsDirectory)
{
    PNTFS_NATIVE_LCB Lcb = FileCB->NativeCcb.Lcb;
    PLIST_ENTRY Bucket = NtfsStreamHashBucket(VolCB, BaseStream->FileReference);
    PLIST_ENTRY Entry;
    NTFS_TUNNEL_NAME Tunnel;
    UNICODE_STRING DeleteName;
    NTSTATUS Status;

    /* TODO: handles left open on an unlinked file keep their old path for rename, link and name queries */
    DeleteName.Buffer = DeletePath;
    DeleteName.Length = DeleteName.MaximumLength = (USHORT)(DeletePathLength * sizeof(WCHAR));
    NtfsCaptureTunnelName(VolCB, FileCB->FileRec, &DeleteName, &Tunnel);
    Status = NtfsMasterFileTableUnlinkFile(NtfsVolumeGetMft(VolCB->DiskVolume),
                                           DeletePath,
                                           DeletePathLength,
                                           IsDirectory,
                                           FileCB->FileRec);
    InterlockedIncrement(&VolCB->DirGeneration);
    NtfsEvictCachedRecord(VolCB, DeletePath, (USHORT)DeletePathLength, FALSE);
    NtfsEvictCachedRecordsOfFile(VolCB, BaseStream->FileReference);
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("NtfsFsdCleanup: unlink failed 0x%08lx\n", Status);
        return;
    }
    NtfsAddTunnelName(VolCB, &Tunnel);
    NtfsRecordNameMissing(VolCB, DeletePath, (USHORT)DeletePathLength);
    NtfsUsnNoteDelete(VolCB, BaseStream->FileReference, TRUE);
    NtfsReportFileChange(VolCB,
                         FileCB,
                         IsDirectory ? FILE_NOTIFY_CHANGE_DIR_NAME : FILE_NOTIFY_CHANGE_FILE_NAME,
                         FILE_ACTION_REMOVED);

    NtfsLockStreamBucket(VolCB, BaseStream->FileReference);
    for (Entry = Bucket->Flink; Entry != Bucket; Entry = Entry->Flink)
    {
        PStreamContextBlock Stream = CONTAINING_RECORD(Entry, StreamContextBlock, HashEntry);

        if (Stream->FileReference == BaseStream->FileReference)
            WriteBooleanRelease(&Stream->Unlinked, TRUE);
    }
    NtfsUnlockStreamBucket(VolCB, BaseStream->FileReference);

    if (Lcb)
        NtfsDetachDeletedLink(Lcb);
}

VOID
NtfsFinalizePendingDelete(_In_ PVolumeContextBlock VolCB,
                          _In_ PFileContextBlock FileCB,
                          _In_ PFILE_OBJECT FileObject,
                          _In_ BOOLEAN DeleteLink)
{
    BOOLEAN IsDirectory =
        !!(NtfsFileRecordGetHeader(FileCB->FileRec)->Flags & FR_IS_DIRECTORY);
    NTSTATUS DeleteStatus;
    PWCHAR DeletePath;
    PWCHAR ResolvedPath = NULL;
    ULONG DeletePathLength;
    BOOLEAN LastLink = TRUE;
    BOOLEAN MetadataAcquired = FALSE;
    BOOLEAN Deleted = FALSE;
    BOOLEAN RecordDeleted = FALSE;
    BOOLEAN StreamDeleted = FALSE;
    PStreamContextBlock* DeleteStreams = NULL;
    SIZE_T DeleteStreamCount = 0;
    SIZE_T StreamIndex;
    PStreamContextBlock BaseStream;
    BOOLEAN FileDeletion;
    BOOLEAN StreamOnly;
    BOOLEAN Unlinked;
    BOOLEAN PosixSemantics;
    BOOLEAN PathVerified = FALSE;
    LONG VerifiedGeneration = 0;

    KeEnterCriticalRegion();
    NtfsAcquireMetadata(VolCB);
    BaseStream = ReadBooleanAcquire(&VolCB->Dismounted)
                     ? NULL
                     : NtfsReferenceStreamContext(VolCB, FileCB->FileRec,
                                                  IsDirectory ? TypeIndexAllocation : TypeData,
                                                  IsDirectory ? L"$I30" : NULL);
    NtfsReleaseMetadata(VolCB);
    if (!BaseStream)
    {
        KeLeaveCriticalRegion();
        return;
    }
    ExAcquireResourceExclusiveLite(&BaseStream->MainResource, TRUE);
    ASSERT(ExIsResourceAcquiredExclusiveLite(&BaseStream->MainResource));
    if (BaseStream->Deleted || (FileCB->StreamCB && FileCB->StreamCB->Deleted))
    {
        ExReleaseResourceLite(&BaseStream->MainResource);
        NtfsDereferenceStreamContext(VolCB, BaseStream);
        KeLeaveCriticalRegion();
        return;
    }
    if (BaseStream->FinalizingDelete)
    {
        ExReleaseResourceLite(&BaseStream->MainResource);
        NtfsDereferenceStreamContext(VolCB, BaseStream);
        KeLeaveCriticalRegion();
        return;
    }
    BaseStream->FinalizingDelete = TRUE;
    NtfsLockStreamBucket(VolCB, BaseStream->FileReference);
    Unlinked = ReadBooleanAcquire(&BaseStream->Unlinked) ||
               (FileCB->StreamCB && ReadBooleanAcquire(&FileCB->StreamCB->Unlinked));
    NtfsUnlockStreamBucket(VolCB, BaseStream->FileReference);
    PosixSemantics = Unlinked || (DeleteLink && FileCB->PosixDelete);
    if (Unlinked)
        DeleteLink = FALSE;
    FileDeletion = BaseStream->DeletePending || Unlinked;
    StreamOnly = !DeleteLink && !FileDeletion && FileCB->RequestedType == TypeData &&
                 FileCB->RequestedStream && FileCB->RequestedStream[0];
    if (FileCB->StreamCB != BaseStream)
        ExAcquireResourceExclusiveLite(NtfsGetMainResource(FileCB), TRUE);
    DeleteStatus = DeleteLink ? NtfsPersistPendingSize(VolCB, FileCB, FALSE) : STATUS_SUCCESS;
    if (FileCB->StreamCB != BaseStream)
        ExReleaseResourceLite(NtfsGetMainResource(FileCB));
    if (!NT_SUCCESS(DeleteStatus))
        goto DeleteDone;
    NtfsAcquireMetadata(VolCB);
    MetadataAcquired = TRUE;
    if (ReadBooleanAcquire(&VolCB->Dismounted))
    {
        DeleteStatus = STATUS_VOLUME_DISMOUNTED;
        goto DeleteDone;
    }
    DeletePath = FileCB->FileName.Buffer;
    DeletePathLength = FileCB->FileName.Length / sizeof(WCHAR);
    if (DeleteLink)
    {
        ULONG Index;

        for (Index = 0; Index < DeletePathLength; Index++)
        {
            if (DeletePath[Index] == L':')
            {
                DeletePathLength = Index;
                break;
            }
        }
    }

    ASSERT(ExIsResourceAcquiredExclusiveLite(&VolCB->MetadataResource));
    if (FileCB->StreamCB && DeleteLink && FileCB->FileRec &&
        VolCB->DirGeneration == FileCB->OpenGeneration)
    {
        ASSERT(NtfsFileRecordGetReference(FileCB->FileRec) == FileCB->StreamCB->FileReference);
        LastLink = NtfsFileRecordGetLinkCount(FileCB->FileRec) <= 1;
        VerifiedGeneration = FileCB->OpenGeneration;
        PathVerified = TRUE;
    }
    else if (FileCB->StreamCB && DeleteLink)
    {
        PNtfsFileRecord NamedRecord = NULL;
        ULONG RemainingNameLength = 0;
        BOOLEAN SameFile;

        DeleteStatus = NtfsMasterFileTableGetFileRecordFromQueryEx(
            NtfsVolumeGetMft(VolCB->DiskVolume),
            DeletePath, DeletePathLength, TRUE,
            &RemainingNameLength, &NamedRecord);
        SameFile = NT_SUCCESS(DeleteStatus) &&
                   RemainingNameLength == 0 && NamedRecord &&
                   NtfsFileRecordGetReference(NamedRecord) ==
                       FileCB->StreamCB->FileReference;
        if (SameFile)
        {
            LastLink = NtfsFileRecordGetLinkCount(NamedRecord) <= 1;
            VerifiedGeneration = VolCB->DirGeneration;
            PathVerified = TRUE;
        }
        if (NamedRecord)
            NtfsFileRecordDestroy(NamedRecord);
        if (!SameFile)
        {
            if (NT_SUCCESS(DeleteStatus))
                DeleteStatus = STATUS_OBJECT_NAME_NOT_FOUND;
            goto DeleteDone;
        }
    }
    if (LastLink)
    {
        if (FileCB->StreamCB)
        {
            FileDeletion |= !StreamOnly;
            DeleteStatus = NtfsPrepareFileDeletion(VolCB,
                                                   StreamOnly ? FileCB->StreamCB : BaseStream,
                                                   !StreamOnly,
                                                   &DeleteStreams, &DeleteStreamCount);
            if (NT_SUCCESS(DeleteStatus) && PosixSemantics)
            {
                for (StreamIndex = 0; StreamIndex < DeleteStreamCount; StreamIndex++)
                {
                    if (!MmCanFileBeTruncated(&DeleteStreams[StreamIndex]->SectionObjectPointers, NULL))
                    {
                        DeleteStatus = STATUS_PENDING;
                        break;
                    }
                }
            }
            if (DeleteStatus == STATUS_PENDING)
            {
                if (DeleteLink && FileCB->PosixDelete)
                {
                    NtfsUnlinkOpenFile(VolCB, FileCB, BaseStream,
                                       DeletePath, DeletePathLength, IsDirectory);
                }
                NtfsReleaseMetadata(VolCB);
                for (StreamIndex = 0; StreamIndex < DeleteStreamCount; StreamIndex++)
                    NtfsDereferenceStreamContext(VolCB, DeleteStreams[StreamIndex]);
                if (DeleteStreams)
                    ExFreePoolWithTag(DeleteStreams, TAG_NTFS);
                ASSERT(BaseStream->FinalizingDelete);
                BaseStream->FinalizingDelete = FALSE;
                ExReleaseResourceLite(&BaseStream->MainResource);
                NtfsDereferenceStreamContext(VolCB, BaseStream);
                KeLeaveCriticalRegion();
                return;
            }
            if (!NT_SUCCESS(DeleteStatus))
                goto DeleteDone;
        }
        NtfsReleaseMetadata(VolCB);
        MetadataAcquired = FALSE;

        for (StreamIndex = 0; StreamIndex < DeleteStreamCount; StreamIndex++)
        {
            PStreamContextBlock Stream = DeleteStreams[StreamIndex];

            ExAcquireResourceExclusiveLite(&Stream->PagingIoResource, TRUE);
            Stream->Deleted = TRUE;
            Stream->SizePending = FALSE;
            ExReleaseResourceLite(&Stream->PagingIoResource);
        }
        if (FileObject->SectionObjectPointer)
        {
            if (FileObject->PrivateCacheMap)
            {
                LARGE_INTEGER Empty = { { 0, 0 } };

                CcUninitializeCacheMap(FileObject, &Empty, NULL);
            }
        }
        for (StreamIndex = 0; StreamIndex < DeleteStreamCount; StreamIndex++)
        {
            PSECTION_OBJECT_POINTERS Sections = &DeleteStreams[StreamIndex]->SectionObjectPointers;

            Sections->ImageSectionObject = NULL;
            CcPurgeCacheSection(Sections, NULL, 0, TRUE);
        }

        NtfsAcquireMetadata(VolCB);
        MetadataAcquired = TRUE;
        if (ReadBooleanAcquire(&VolCB->Dismounted))
        {
            DeleteStatus = STATUS_VOLUME_DISMOUNTED;
            goto DeleteDone;
        }
    }
    DeleteStatus = STATUS_SUCCESS;
    ASSERT(ExIsResourceAcquiredExclusiveLite(&VolCB->MetadataResource));
    if (FileCB->StreamCB && LastLink && !Unlinked &&
        !(PathVerified && VolCB->DirGeneration == VerifiedGeneration))
    {
        PNtfsFileRecord NamedRecord = NULL;
        ULONG RemainingNameLength = 0;
        BOOLEAN SameFile;

        SameFile = NT_SUCCESS(NtfsMasterFileTableGetFileRecordFromQueryEx(
                       NtfsVolumeGetMft(VolCB->DiskVolume),
                       DeletePath,
                       DeletePathLength,
                       TRUE,
                       &RemainingNameLength,
                       &NamedRecord)) &&
                   RemainingNameLength == 0 &&
                   NamedRecord &&
                   NtfsFileRecordGetNumber(NamedRecord) ==
                       NtfsFileRecordGetNumber(FileCB->FileRec) &&
                   NtfsFileRecordGetHeader(NamedRecord)->SequenceNumber ==
                       NtfsFileRecordGetHeader(FileCB->FileRec)->SequenceNumber;
        if (NamedRecord)
            NtfsFileRecordDestroy(NamedRecord);
        if (!SameFile)
        {
            ULONG ResolvedLength = 0;
            ULONG SuffixOffset = 0;
            ULONG SuffixLength;
            ULONG Capacity = MAXUSHORT / sizeof(WCHAR) - 1;

            if (DeleteLink)
            {
                DeleteStatus = STATUS_OBJECT_NAME_NOT_FOUND;
                goto DeleteDone;
            }

            while (SuffixOffset < DeletePathLength && DeletePath[SuffixOffset] != L':')
                SuffixOffset++;
            SuffixLength = DeletePathLength - SuffixOffset;

            ResolvedPath = ExAllocatePoolWithTag(PagedPool, MAXUSHORT, TAG_NTFS);
            if (!ResolvedPath)
                DeleteStatus = STATUS_INSUFFICIENT_RESOURCES;
            else
            {
                DeleteStatus = NtfsMasterFileTableGetPathFromFileReference(
                    NtfsVolumeGetMft(VolCB->DiskVolume),
                    FileCB->StreamCB->FileReference,
                    ResolvedPath,
                    Capacity,
                    &ResolvedLength);
            }
            if (NT_SUCCESS(DeleteStatus) &&
                (ResolvedLength > Capacity || SuffixLength > Capacity - ResolvedLength))
            {
                DeleteStatus = STATUS_NAME_TOO_LONG;
            }
            if (NT_SUCCESS(DeleteStatus))
            {
                RtlCopyMemory(ResolvedPath + ResolvedLength,
                              DeletePath + SuffixOffset,
                              SuffixLength * sizeof(WCHAR));
                ResolvedLength += SuffixLength;
                ResolvedPath[ResolvedLength] = UNICODE_NULL;
                DeletePath = ResolvedPath;
                DeletePathLength = ResolvedLength;
            }
        }
    }
    if (NT_SUCCESS(DeleteStatus) && StreamOnly)
    {
        DeleteStatus = NtfsRefreshDirectoryRecord(VolCB, FileCB);
        if (NT_SUCCESS(DeleteStatus))
        {
            DeleteStatus = NtfsFileRecordDeleteNamedDataStream(FileCB->FileRec,
                                                               FileCB->RequestedStream);
        }
        Deleted = NT_SUCCESS(DeleteStatus);
        StreamDeleted = Deleted;
        if (StreamDeleted)
            NtfsUsnPostChange(VolCB, FileCB, USN_REASON_STREAM_CHANGE, NULL);
    }
    else if (NT_SUCCESS(DeleteStatus) && Unlinked)
    {
        DeleteStatus = NtfsMasterFileTableDeleteUnlinkedFile(NtfsVolumeGetMft(VolCB->DiskVolume),
                                                             BaseStream->FileReference,
                                                             &RecordDeleted);
        Deleted = NT_SUCCESS(DeleteStatus);
    }
    else if (NT_SUCCESS(DeleteStatus))
    {
        NTFS_TUNNEL_NAME Tunnel;
        UNICODE_STRING DeleteName;

        DeleteName.Buffer = DeletePath;
        DeleteName.Length = DeleteName.MaximumLength =
            (USHORT)(DeletePathLength * sizeof(WCHAR));
        NtfsCaptureTunnelName(VolCB, FileCB->FileRec, &DeleteName, &Tunnel);
        DeleteStatus = NtfsMasterFileTableDeleteFileEx(
            NtfsVolumeGetMft(VolCB->DiskVolume),
            DeletePath,
            DeletePathLength,
            IsDirectory,
            FileCB->FileRec,
            LastLink,
            &RecordDeleted);
        Deleted = NT_SUCCESS(DeleteStatus);
        if (Deleted)
            NtfsAddTunnelName(VolCB, &Tunnel);
    }
    InterlockedIncrement(&VolCB->DirGeneration);
    if (!StreamOnly && !Unlinked)
    {
        NtfsEvictCachedRecord(VolCB,
                              DeletePath,
                              (USHORT)DeletePathLength,
                              RecordDeleted);
        if (!Deleted || LastLink || RecordDeleted)
            NtfsEvictCachedRecordsOfFile(VolCB, FileCB->StreamCB->FileReference);
    }
    if (Deleted && !Unlinked)
        NtfsRecordNameMissing(VolCB, DeletePath, (USHORT)DeletePathLength);
    if (Deleted && DeleteLink && FileCB->PosixDelete && FileCB->NativeCcb.Lcb)
        NtfsDetachDeletedLink(FileCB->NativeCcb.Lcb);
    if (Deleted && !StreamOnly && !Unlinked)
    {
        NtfsUsnNoteDelete(VolCB, FileCB->StreamCB->FileReference, LastLink);
        NtfsReportFileChange(VolCB,
                             FileCB,
                             IsDirectory ? FILE_NOTIFY_CHANGE_DIR_NAME : FILE_NOTIFY_CHANGE_FILE_NAME,
                             FILE_ACTION_REMOVED);
    }

DeleteDone:
    if (!MetadataAcquired)
    {
        NtfsAcquireMetadata(VolCB);
        MetadataAcquired = TRUE;
    }
    if (!RecordDeleted && !StreamDeleted && FileCB->StreamCB)
    {
        PLIST_ENTRY Bucket = NtfsStreamHashBucket(VolCB, FileCB->StreamCB->FileReference);
        PLIST_ENTRY Entry;

        NtfsLockStreamBucket(VolCB, FileCB->StreamCB->FileReference);
        for (Entry = Bucket->Flink; Entry != Bucket; Entry = Entry->Flink)
        {
            PStreamContextBlock Stream = CONTAINING_RECORD(Entry, StreamContextBlock, HashEntry);

            if (Stream == FileCB->StreamCB ||
                (FileDeletion && Stream->FileReference == FileCB->StreamCB->FileReference))
            {
                PLIST_ENTRY CcbEntry;

                Stream->DeletePending = FALSE;
                if (FileDeletion)
                {
                    for (CcbEntry = Stream->NativeScb.CcbList.Flink;
                         CcbEntry != &Stream->NativeScb.CcbList;
                         CcbEntry = CcbEntry->Flink)
                    {
                        PNTFS_NATIVE_CCB Ccb = CONTAINING_RECORD(CcbEntry, NTFS_NATIVE_CCB, StreamEntry);
                        PFileContextBlock Other = CONTAINING_RECORD(Ccb, FileContextBlock, NativeCcb);

                        Other->DeletePending = FALSE;
                        if (Ccb->FileObject)
                            Ccb->FileObject->DeletePending = FALSE;
                    }
                }
            }
        }
        NtfsUnlockStreamBucket(VolCB, FileCB->StreamCB->FileReference);
    }
    if (DeleteLink && !(FileCB->NativeCcb.Lcb && NtfsIsLinkDetached(FileCB->NativeCcb.Lcb)))
        NtfsSetLinkDeletePending(FileCB, FALSE);
    NtfsReleaseMetadata(VolCB);
    if (ResolvedPath)
        ExFreePoolWithTag(ResolvedPath, TAG_NTFS);
    for (StreamIndex = 0; StreamIndex < DeleteStreamCount; StreamIndex++)
    {
        PStreamContextBlock Stream = DeleteStreams[StreamIndex];

        if (!RecordDeleted && !StreamDeleted)
        {
            ExAcquireResourceExclusiveLite(&Stream->PagingIoResource, TRUE);
            Stream->Deleted = FALSE;
            ExReleaseResourceLite(&Stream->PagingIoResource);
        }
        NtfsDereferenceStreamContext(VolCB, Stream);
    }
    if (DeleteStreams)
        ExFreePoolWithTag(DeleteStreams, TAG_NTFS);
    ASSERT(BaseStream->FinalizingDelete);
    BaseStream->FinalizingDelete = FALSE;
    ExReleaseResourceLite(&BaseStream->MainResource);
    NtfsDereferenceStreamContext(VolCB, BaseStream);
    KeLeaveCriticalRegion();

    if (!NT_SUCCESS(DeleteStatus))
        DPRINT1("NtfsFsdCleanup: delete failed 0x%08lx\n", DeleteStatus);
}

VOID
NtfsCleanupFailedCreate(_In_ PVolumeContextBlock VolCB,
                        _In_ PFileContextBlock FileCB,
                        _In_ PFILE_OBJECT FileObject)
{
    BOOLEAN DeleteLink = FALSE;
    BOOLEAN DeleteRequested;

    if (!FileCB->StreamCB || !FileCB->NativeCcb.StreamEntry.Flink)
        return;
    KeEnterCriticalRegion();
    NtfsAcquireMetadata(VolCB);
    if (FileCB->CleanupComplete)
    {
        NtfsReleaseMetadata(VolCB);
        KeLeaveCriticalRegion();
        return;
    }
    FileCB->CleanupComplete = TRUE;
    if (FileCB->ShareAccessSet)
    {
        NtfsLockStreamBucket(VolCB, FileCB->StreamCB->FileReference);
        IoRemoveShareAccess(FileObject, &FileCB->StreamCB->ShareAccess);
        FileCB->ShareAccessSet = FALSE;
        InterlockedDecrement(&FileCB->StreamCB->UncleanCount);
        NtfsUnlockStreamBucket(VolCB, FileCB->StreamCB->FileReference);
    }
    if (FileCB->NativeCcb.Lcb)
    {
        ASSERT(FileCB->NativeCcb.Lcb->CleanupCount != 0);
        FileCB->NativeCcb.Lcb->CleanupCount--;
        DeleteLink = FileCB->DeletePending && FileCB->NativeCcb.Lcb->CleanupCount == 0;
    }
    DeleteRequested = DeleteLink ||
        (FileCB->StreamCB->DeletePending && FileCB->StreamCB->UncleanCount == 0);
    NtfsReleaseMetadata(VolCB);
    KeLeaveCriticalRegion();
    if (DeleteRequested && VolCB->DiskVolume && FileCB->FileRec &&
        !NtfsVolumeIsReadOnly(VolCB->DiskVolume) && FileCB->FileName.Length != 0)
    {
        NtfsFinalizePendingDelete(VolCB, FileCB, FileObject, DeleteLink);
    }
}

static
VOID
NtfsRefreshNames(_In_ PVolumeContextBlock VolCB,
                 _In_ PFileContextBlock FileCB)
{
    const ACCESS_MASK ChangeAccess = FILE_WRITE_DATA | FILE_APPEND_DATA | FILE_WRITE_EA | FILE_WRITE_ATTRIBUTES |
                                     DELETE | WRITE_DAC | WRITE_OWNER | ACCESS_SYSTEM_SECURITY;
    BOOLEAN IsDirectory;
    BOOLEAN Acquired;
    BOOLEAN Outdated;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(FileCB->FileRec != NULL);
    ASSERT(FileCB->StreamCB != NULL);
    if (FileCB->Txf || !VolCB->DiskVolume || NtfsVolumeIsReadOnly(VolCB->DiskVolume) ||
        NtfsFileRecordGetNumber(FileCB->FileRec) == _Root)
    {
        return;
    }
    IsDirectory = !!(NtfsFileRecordGetHeader(FileCB->FileRec)->Flags & FR_IS_DIRECTORY);
    if (!IsDirectory && !(FileCB->DesiredAccess & ChangeAccess))
        return;

    KeEnterCriticalRegion();
    Acquired = NtfsAcquireMetadataSharedUnlessHeld(VolCB);
    Outdated = (IsDirectory && FileCB->OpenGeneration != ReadAcquire(&VolCB->DirGeneration)) ||
               NtfsFileRecordNamesAreOutdated(FileCB->FileRec);
    if (Acquired)
        NtfsReleaseMetadataShared(VolCB);
    if (!Outdated)
    {
        KeLeaveCriticalRegion();
        return;
    }

    ASSERT(Acquired || ExIsResourceAcquiredExclusiveLite(&VolCB->MetadataResource));
    NtfsAcquireMetadata(VolCB);
    if (!VolCB->Dismounted && !FileCB->StreamCB->DeletePending && !FileCB->StreamCB->Deleted &&
        !FileCB->StreamCB->Unlinked)
    {
        Status = NtfsRefreshDirectoryRecord(VolCB, FileCB);
        if (NT_SUCCESS(Status) && NtfsFileRecordNamesAreOutdated(FileCB->FileRec))
        {
            Status = NtfsFileRecordRefreshNames(FileCB->FileRec);
            InterlockedIncrement(&VolCB->DirGeneration);
        }
        if (!NT_SUCCESS(Status))
            DPRINT1("The listed times of a file were not updated: 0x%08lx\n", Status);
    }
    NtfsReleaseMetadata(VolCB);
    KeLeaveCriticalRegion();
}

_Function_class_(IRP_MJ_CLEANUP)
_Function_class_(DRIVER_DISPATCH)
NTSTATUS
NTAPI
NtfsFsdCleanup(_In_ PDEVICE_OBJECT VolumeDeviceObject,
               _Inout_ PIRP Irp)
{
    /* Overview:
     * If the device object is the control device, complete the IRP.
     * Otherwise, perform any cleanup as needed.
     * See: https://learn.microsoft.com/en-us/windows-hardware/drivers/ifs/irp-mj-cleanup
     */
    PIO_STACK_LOCATION IrpSp;
    PFileContextBlock FileCB;
    BOOLEAN FirstCleanup = FALSE;

    if (VolumeDeviceObject == NtfsDiskFileSystemDeviceObject)
    {
        // DeviceObject represents FileSystem
        Irp->IoStatus.Status = STATUS_SUCCESS;
        Irp->IoStatus.Information = 0;
        IoCompleteRequest(Irp, IO_NO_INCREMENT);
        return STATUS_SUCCESS;
    }

    IrpSp = IoGetCurrentIrpStackLocation(Irp);
    FileCB = NtfsGetFileContext(IrpSp->FileObject);

    if (FileCB && !FileCB->CleanupComplete)
    {
        PVolumeContextBlock VolCB =
            (PVolumeContextBlock)VolumeDeviceObject->DeviceExtension;
        BOOLEAN NotifyUnlock = FALSE;
        PVPB NewVpb = NULL;

        if (FileCB->IsVolumeOpen)
        {
            KIRQL OldIrql;

            ExAcquireFastMutex(&VolCB->VolumeStateMutex);
            if (FileCB->VolumeUnlocked)
            {
                ASSERT(VolCB->UnlockedVolumeHandleCount > 0);
                VolCB->UnlockedVolumeHandleCount--;
            }
            if (VolCB->VolumeHandleCount > 0)
            {
                IoRemoveShareAccess(IrpSp->FileObject,
                                    &VolCB->VolumeShareAccess);
                VolCB->VolumeHandleCount--;
            }

            if (VolCB->VolumeLockOwner == IrpSp->FileObject)
            {
                NotifyUnlock = !VolCB->VolumeLockPending;
                NtfsDropVolumeLock(VolCB);
                IoAcquireVpbSpinLock(&OldIrql);
                VolumeDeviceObject->Vpb->Flags &= ~VPB_LOCKED;
                if (!VolCB->Dismounted)
                {
                    VolumeDeviceObject->Vpb->Flags &=
                        ~VPB_DIRECT_WRITES_ALLOWED;
                }
                IoReleaseVpbSpinLock(OldIrql);
            }
            NtfsRemoveOpenHandle(VolCB);
            WriteBooleanRelease(&FileCB->CleanupComplete, TRUE);
            NewVpb = NtfsTakeDismountVpb(VolCB, FileCB);
            ExReleaseFastMutex(&VolCB->VolumeStateMutex);
        }
        else
        {
            NtfsRemoveOpenHandle(VolCB);
            FileCB->CleanupComplete = TRUE;
        }
        FirstCleanup = TRUE;

        if (FileCB->IsVolumeOpen)
        {
            NtfsCancelShrink(VolCB, IrpSp->FileObject);
            NtfsUsnCleanupVolumeOpen(VolCB, IrpSp->FileObject);
            if (NewVpb)
                NtfsCompleteDismount(VolumeDeviceObject, NewVpb);
        }

        if (NotifyUnlock)
        {
            NtfsUpdateUseTracking(VolCB);
            FsRtlNotifyVolumeEvent(IrpSp->FileObject,
                                   FSRTL_VOLUME_UNLOCK);
        }
        InterlockedOr((volatile LONG *)&IrpSp->FileObject->Flags, FO_CLEANUP_COMPLETE);
    }

    // Do not free the FCB/stream structures here. Cleanup is called when the
    // last handle is closed, but the file object may still be referenced by
    // the cache/section. The actual deallocation is done on IRP_MJ_CLOSE.
    if (FileCB)
    {
        PVolumeContextBlock VolCB =
            (PVolumeContextBlock)VolumeDeviceObject->DeviceExtension;
        BOOLEAN LastHandle;
        BOOLEAN DeleteLink = FALSE;
        PVOID UsnClose = NULL;

        if (FileCB->FileDir && VolCB->NotifySync)
        {
            KeEnterCriticalRegion();
            FsRtlNotifyCleanup(VolCB->NotifySync,
                               &VolCB->NotifyList,
                               FileCB);
            KeLeaveCriticalRegion();
        }
        NtfsTxfCleanup(VolCB, FileCB);
        LastHandle = TRUE;
        if (FileCB->StreamCB)
        {
            FsRtlCheckOplock(&FileCB->StreamCB->Oplock, Irp, NULL, NULL, NULL);
            // Byte-range locks belong to the handle, so they end with it.
            FsRtlFastUnlockAll(&FileCB->StreamCB->FileLock,
                               IrpSp->FileObject,
                               IoGetRequestorProcess(Irp),
                               NULL);
            if (FileCB->ShareAccessSet)
            {
                NtfsLockStreamBucket(VolCB, FileCB->StreamCB->FileReference);
                IoRemoveShareAccess(IrpSp->FileObject,
                                    &FileCB->StreamCB->ShareAccess);
                NtfsUnlockStreamBucket(VolCB, FileCB->StreamCB->FileReference);
                FileCB->ShareAccessSet = FALSE;
                LastHandle = InterlockedDecrement(&FileCB->StreamCB->UncleanCount) == 0;
            }
            else
            {
                LastHandle = FileCB->StreamCB->UncleanCount == 0;
            }
        }

        if (FirstCleanup)
        {
            BOOLEAN Exclusive = (FileCB->CreateOptions & FILE_DELETE_ON_CLOSE) != 0;
            BOOLEAN Acquired = FALSE;
            BOOLEAN Locked = FALSE;

            KeEnterCriticalRegion();
            if (Exclusive)
            {
                NtfsAcquireMetadata(VolCB);
            }
            else
            {
                Acquired = NtfsAcquireMetadataSharedUnlessHeld(VolCB);
                Locked = NtfsLockOpenLinks(VolCB);
            }
            if (FileCB->CreateOptions & FILE_DELETE_ON_CLOSE)
            {
                if (FileCB->NativeCcb.Lcb &&
                    !(FileCB->RequestedType == TypeData &&
                      FileCB->RequestedStream && FileCB->RequestedStream[0]))
                {
                    NtfsSetLinkDeletePending(FileCB, TRUE);
                }
                else if (FileCB->StreamCB)
                {
                    FileCB->StreamCB->DeletePending = TRUE;
                }
                if (FileCB->FileDir && VolCB->NotifySync)
                {
                    FsRtlNotifyFullChangeDirectory(VolCB->NotifySync,
                                                   &VolCB->NotifyList,
                                                   IrpSp->FileObject->FsContext,
                                                   NULL,
                                                   FALSE,
                                                   FALSE,
                                                   0,
                                                   NULL,
                                                   NULL,
                                                   NULL);
                }
            }
            if (FileCB->NativeCcb.Lcb)
            {
                ASSERT(FileCB->NativeCcb.Lcb->CleanupCount != 0);
                FileCB->NativeCcb.Lcb->CleanupCount--;
                DeleteLink = FileCB->DeletePending &&
                             !NtfsIsLinkDetached(FileCB->NativeCcb.Lcb) &&
                             (FileCB->NativeCcb.Lcb->CleanupCount == 0 || FileCB->PosixDelete);
            }
            if (Exclusive)
            {
                NtfsReleaseMetadata(VolCB);
            }
            else
            {
                NtfsUnlockOpenLinks(VolCB, Locked);
                if (Acquired)
                    NtfsReleaseMetadataShared(VolCB);
            }
            KeLeaveCriticalRegion();
        }

        if (FileCB->StreamCB &&
            (ReadBooleanAcquire(&FileCB->StreamCB->SizePending) || (LastHandle && ReadAcquire(&FileCB->StreamCB->TrimOnClose))) &&
            !FileCB->DeletePending && !(FileCB->CreateOptions & FILE_DELETE_ON_CLOSE))
        {
            KeEnterCriticalRegion();
            ExAcquireResourceExclusiveLite(NtfsGetMainResource(FileCB), TRUE);
            NtfsPersistPendingSize(VolCB, FileCB, LastHandle);
            ExReleaseResourceLite(NtfsGetMainResource(FileCB));
            KeLeaveCriticalRegion();
        }

        if (FirstCleanup && FileCB->StreamCB && FileCB->FileRec && !FileCB->DeletePending &&
            !(FileCB->CreateOptions & FILE_DELETE_ON_CLOSE))
        {
            if (ReadAcquire(&FileCB->ArchivePending))
            {
                KeEnterCriticalRegion();
                ExAcquireResourceExclusiveLite(NtfsGetMainResource(FileCB), TRUE);
                NtfsApplyPendingArchive(VolCB, FileCB);
                ExReleaseResourceLite(NtfsGetMainResource(FileCB));
                KeLeaveCriticalRegion();
            }
            NtfsRefreshNames(VolCB, FileCB);
        }

        if (FirstCleanup && !FileCB->IsVolumeOpen)
            UsnClose = NtfsUsnCaptureClose(VolCB, FileCB);

        /* The handle is going away, so a requested delete happens now. */
        if (FirstCleanup &&
            (DeleteLink || (FileCB->StreamCB
                 ? (FileCB->StreamCB->DeletePending && LastHandle)
                 : (FileCB->DeletePending || (FileCB->CreateOptions & FILE_DELETE_ON_CLOSE)))) &&
            VolCB->DiskVolume &&
            !NtfsVolumeIsReadOnly(VolCB->DiskVolume) &&
            FileCB->FileName.Length != 0)
        {
            /*
             * Cached pages of a file that is about to stop existing must go
             * before it does, or the cache manager keeps trying to write them
             * back to a record that has been freed.
             */
                /* TRUE also tears down the shared map, which outlives the
                 * private one and is what keeps retrying the write-back. */
            NtfsFinalizePendingDelete(VolCB, FileCB, IrpSp->FileObject, DeleteLink);
        }
        NtfsUsnFinishClose(VolCB, FileCB, UsnClose);

        if (FirstCleanup && FileCB->NotifyFilter)
        {
            ULONG NotifyFilter = FileCB->NotifyFilter;

            FileCB->NotifyFilter = 0;
            if (FileCB->RequestedStream && FileCB->RequestedStream[0])
                NotifyFilter &= ~FILE_NOTIFY_CHANGE_SIZE;
            if (NotifyFilter && !(FileCB->StreamCB && FileCB->StreamCB->Deleted))
                NtfsReportFileChange(VolCB, FileCB, NotifyFilter, FILE_ACTION_MODIFIED);
        }

        /* The cache holds a file-object reference, so waiting for CLOSE to
         * release the private map prevents normal cached files from closing. */
        if (IrpSp->FileObject->PrivateCacheMap)
            CcUninitializeCacheMap(IrpSp->FileObject, NULL, NULL);
    }

    Irp->IoStatus.Status = STATUS_SUCCESS;
    Irp->IoStatus.Information = 0;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    NtfsReleaseDismountedVolume(VolumeDeviceObject);
    return STATUS_SUCCESS;
}
