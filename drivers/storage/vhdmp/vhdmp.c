/*
 * PROJECT:     LiberNT VHD Loopback Controller
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Surfaces ISO, VHD and VHDX image files as SCSI CD-ROM and disk devices
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "vhdmp.h"

#define NDEBUG
#include <debug.h>

static const GUID VhdmpCdRomInterface = { 0x53f56308, 0xb6bf, 0x11d0, { 0x94, 0xf2, 0x00, 0xa0, 0xc9, 0x1e, 0xfb, 0x8b } };
static const WCHAR VhdmpDeviceId[] = L"SCSI\\CdRom&Ven_Msft&Prod_Virtual_DVD-ROM";
static const WCHAR VhdmpHardwareIds[] =
    L"SCSI\\CdRomMsft____Virtual_DVD-ROM_1.0_\0"
    L"SCSI\\CdRomMsft____Virtual_DVD-ROM_\0"
    L"SCSI\\CdRomMsft____\0"
    L"SCSI\\Msft____Virtual_DVD-ROM_1\0"
    L"Msft____Virtual_DVD-ROM_1\0"
    L"GenCdRom\0";
static const WCHAR VhdmpCompatibleIds[] = L"SCSI\\CdRom\0SCSI\\RAW\0";
static const WCHAR VhdmpDescription[] = L"Msft Virtual DVD-ROM SCSI CdRom Device";
static const GUID VhdmpInterfaceArrival = { 0xcb3a4004, 0x46f0, 0x11d0, { 0xb0, 0x8f, 0x00, 0x60, 0x97, 0x13, 0x05, 0x3f } };
static const GUID VhdmpVolumeInterface = { 0x53f5630d, 0xb6bf, 0x11d0, { 0x94, 0xf2, 0x00, 0xa0, 0xc9, 0x1e, 0xfb, 0x8b } };
static const GUID VhdmpDiskInterface = { 0x53f56307, 0xb6bf, 0x11d0, { 0x94, 0xf2, 0x00, 0xa0, 0xc9, 0x1e, 0xfb, 0x8b } };
static const WCHAR VhdmpDiskDeviceId[] = L"SCSI\\Disk&Ven_Msft&Prod_Virtual_Disk";
static const WCHAR VhdmpDiskHardwareIds[] =
    L"SCSI\\DiskMsft____Virtual_Disk____1.0_\0"
    L"SCSI\\DiskMsft____Virtual_Disk____\0"
    L"SCSI\\DiskMsft____\0"
    L"SCSI\\Msft____Virtual_Disk____1\0"
    L"Msft____Virtual_Disk____1\0"
    L"GenDisk\0";
static const WCHAR VhdmpDiskCompatibleIds[] = L"SCSI\\Disk\0SCSI\\RAW\0";
static const WCHAR VhdmpDiskDescription[] = L"Msft Virtual Disk SCSI Disk Device";

static DRIVER_DISPATCH VhdmpDispatch;
static DRIVER_ADD_DEVICE VhdmpAddDevice;
static DRIVER_UNLOAD VhdmpUnload;
static KSTART_ROUTINE VhdmpWorker;
DRIVER_INITIALIZE DriverEntry;

static
VOID
VhdmpFreeString(
    _Inout_ PUNICODE_STRING String)
{
    if (String->Buffer)
        ExFreePoolWithTag(String->Buffer, TAG_VHDMP);
    RtlInitEmptyUnicodeString(String, NULL, 0);
}

static
NTSTATUS
VhdmpCopyString(
    _Out_ PUNICODE_STRING Destination,
    _In_ PCUNICODE_STRING Source)
{
    RtlInitEmptyUnicodeString(Destination, NULL, 0);
    if (!Source->Length)
        return STATUS_SUCCESS;
    Destination->Buffer = ExAllocatePoolWithTag(PagedPool, Source->Length, TAG_VHDMP);
    if (!Destination->Buffer)
        return STATUS_INSUFFICIENT_RESOURCES;
    Destination->MaximumLength = Source->Length;
    RtlCopyUnicodeString(Destination, Source);
    return STATUS_SUCCESS;
}

static
NTSTATUS
VhdmpCaptureString(
    _Out_ PUNICODE_STRING Destination,
    _In_reads_bytes_(BufferLength) PUCHAR Buffer,
    _In_ ULONG BufferLength,
    _In_ PVHDMP_STRING String)
{
    UNICODE_STRING Source;

    RtlInitEmptyUnicodeString(Destination, NULL, 0);
    if (!String->Length)
        return STATUS_SUCCESS;
    if ((String->Offset | String->Length) & 1 ||
        String->Length > MAXUSHORT - 1 ||
        String->Offset > BufferLength ||
        String->Length > BufferLength - String->Offset)
    {
        return STATUS_INVALID_PARAMETER;
    }
    Source.Buffer = (PWCH)(Buffer + String->Offset);
    Source.Length = Source.MaximumLength = (USHORT)String->Length;
    return VhdmpCopyString(Destination, &Source);
}

static
NTSTATUS
VhdmpCompleteIrp(
    _In_ PIRP Irp,
    _In_ NTSTATUS Status,
    _In_ ULONG_PTR Information)
{
    Irp->IoStatus.Status = Status;
    Irp->IoStatus.Information = Information;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return Status;
}

static
PVOID
VhdmpAllocateIdString(
    _In_reads_bytes_(Size) PCWSTR Source,
    _In_ SIZE_T Size)
{
    PWCHAR Buffer;

    Buffer = ExAllocatePoolWithTag(PagedPool, Size, TAG_VHDMP);
    if (Buffer)
        RtlCopyMemory(Buffer, Source, Size);
    return Buffer;
}

static
NTSTATUS
VhdmpSrbStatusToNtStatus(
    _In_ UCHAR SrbStatus)
{
    switch (SRB_STATUS(SrbStatus))
    {
        case SRB_STATUS_SUCCESS:
            return STATUS_SUCCESS;
        case SRB_STATUS_INVALID_REQUEST:
            return STATUS_INVALID_DEVICE_REQUEST;
        case SRB_STATUS_NO_DEVICE:
            return STATUS_NO_SUCH_DEVICE;
        default:
            return STATUS_IO_DEVICE_ERROR;
    }
}

static
VOID
VhdmpExecuteSrb(
    _Inout_ PVHDMP_DISK Disk,
    _Inout_ PIRP Irp)
{
    PSCSI_REQUEST_BLOCK Srb = IoGetCurrentIrpStackLocation(Irp)->Parameters.Scsi.Srb;
    PUCHAR Buffer = NULL;
    PUCHAR Mapped;
    ULONG_PTR Offset;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(Srb->Function == SRB_FUNCTION_EXECUTE_SCSI);

    if (Srb->DataTransferLength)
    {
        if (Irp->MdlAddress)
        {
            Offset = (PUCHAR)Srb->DataBuffer - (PUCHAR)MmGetMdlVirtualAddress(Irp->MdlAddress);
            if (Offset > MmGetMdlByteCount(Irp->MdlAddress) ||
                Srb->DataTransferLength > MmGetMdlByteCount(Irp->MdlAddress) - Offset)
            {
                Srb->SrbStatus = SRB_STATUS_INVALID_REQUEST;
                goto Done;
            }
            Mapped = MmGetSystemAddressForMdlSafe(Irp->MdlAddress, NormalPagePriority | MdlMappingNoExecute);
            if (!Mapped)
            {
                Srb->SrbStatus = SRB_STATUS_ERROR;
                goto Done;
            }
            Buffer = Mapped + Offset;
        }
        else
        {
            Buffer = Srb->DataBuffer;
        }
    }

    if (Srb->DataTransferLength && !Buffer)
        Srb->SrbStatus = SRB_STATUS_INVALID_REQUEST;
    else
        VhdmpExecuteCdb(Disk, Srb, Buffer);

Done:
    Irp->IoStatus.Status = VhdmpSrbStatusToNtStatus(Srb->SrbStatus);
    Irp->IoStatus.Information = NT_SUCCESS(Irp->IoStatus.Status) ? Srb->DataTransferLength : 0;
}

static
VOID
NTAPI
VhdmpWorker(
    _In_ PVOID Context)
{
    PVHDMP_DISK Disk = Context;
    PSCSI_REQUEST_BLOCK Srb;
    PLIST_ENTRY Entry;
    KIRQL OldIrql;
    PIRP Irp;

    for (;;)
    {
        KeWaitForSingleObject(&Disk->QueueEvent, Executive, KernelMode, FALSE, NULL);
        for (;;)
        {
            KeAcquireSpinLock(&Disk->QueueLock, &OldIrql);
            if (IsListEmpty(&Disk->Queue))
            {
                BOOLEAN Stopping = Disk->Stopping;

                KeReleaseSpinLock(&Disk->QueueLock, OldIrql);
                if (Stopping)
                    PsTerminateSystemThread(STATUS_SUCCESS);
                break;
            }
            Entry = RemoveHeadList(&Disk->Queue);
            KeReleaseSpinLock(&Disk->QueueLock, OldIrql);

            Irp = CONTAINING_RECORD(Entry, IRP, Tail.Overlay.ListEntry);
            if (IoGetCurrentIrpStackLocation(Irp)->MajorFunction != IRP_MJ_SCSI)
            {
                ASSERT(Disk->NonPnp);
                if (Disk->Stopping)
                {
                    Irp->IoStatus.Status = STATUS_NO_SUCH_DEVICE;
                    Irp->IoStatus.Information = 0;
                }
                else if (IoGetCurrentIrpStackLocation(Irp)->MajorFunction == IRP_MJ_FLUSH_BUFFERS)
                {
                    /* The queue is serial: every write queued before the flush
                     * has already completed, so flushing the backing file here
                     * carries the whole pending state with it */
                    Irp->IoStatus.Status = VhdmpImageFlush(Disk->Image);
                    Irp->IoStatus.Information = 0;
                }
                else
                {
                    VhdmpNonPnpTransfer(Disk, Irp);
                }
            }
            else if (Disk->Stopping)
            {
                Srb = IoGetCurrentIrpStackLocation(Irp)->Parameters.Scsi.Srb;
                Srb->SrbStatus = SRB_STATUS_NO_DEVICE;
                Srb->DataTransferLength = 0;
                Irp->IoStatus.Status = STATUS_NO_SUCH_DEVICE;
                Irp->IoStatus.Information = 0;
            }
            else
            {
                VhdmpExecuteSrb(Disk, Irp);
            }
            IoCompleteRequest(Irp, IO_DISK_INCREMENT);
        }
    }
}

static
NTSTATUS
VhdmpQueueSrb(
    _In_ PVHDMP_DISK Disk,
    _In_ PIRP Irp)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    PSCSI_REQUEST_BLOCK Srb = Stack->MajorFunction == IRP_MJ_SCSI ? Stack->Parameters.Scsi.Srb : NULL;
    KIRQL OldIrql;

    IoMarkIrpPending(Irp);
    KeAcquireSpinLock(&Disk->QueueLock, &OldIrql);
    if (Disk->Stopping)
    {
        KeReleaseSpinLock(&Disk->QueueLock, OldIrql);
        if (Srb)
        {
            Srb->SrbStatus = SRB_STATUS_NO_DEVICE;
            Srb->DataTransferLength = 0;
        }
        Irp->IoStatus.Status = STATUS_NO_SUCH_DEVICE;
        Irp->IoStatus.Information = 0;
        IoCompleteRequest(Irp, IO_NO_INCREMENT);
        return STATUS_PENDING;
    }
    InsertTailList(&Disk->Queue, &Irp->Tail.Overlay.ListEntry);
    KeReleaseSpinLock(&Disk->QueueLock, OldIrql);
    KeSetEvent(&Disk->QueueEvent, IO_NO_INCREMENT, FALSE);
    return STATUS_PENDING;
}

static
VOID
VhdmpReleaseBacking(
    _Inout_ PVHDMP_DISK Disk)
{
    KIRQL OldIrql;

    PAGED_CODE();

    if (InterlockedExchange(&Disk->Released, 1))
        return;

    if (Disk->Worker)
    {
        KeAcquireSpinLock(&Disk->QueueLock, &OldIrql);
        Disk->Stopping = TRUE;
        KeReleaseSpinLock(&Disk->QueueLock, OldIrql);
        KeSetEvent(&Disk->QueueEvent, IO_NO_INCREMENT, FALSE);
        KeWaitForSingleObject(Disk->Worker, Executive, KernelMode, FALSE, NULL);
        ObDereferenceObject(Disk->Worker);
        Disk->Worker = NULL;
    }
    ASSERT(IsListEmpty(&Disk->Queue));

    if (Disk->Image)
    {
        VhdmpImageRelease(Disk->Image);
        Disk->Image = NULL;
    }
    KeSetEvent(&Disk->RemovedEvent, IO_NO_INCREMENT, FALSE);
}

static
VOID
VhdmpDeleteDisk(
    _Inout_ PVHDMP_DISK Disk)
{
    PVHDMP_HBA Hba = Disk->Hba;

    PAGED_CODE();
    ASSERT(!Disk->Present);
    ASSERT(Disk->Released);
    ASSERT(!Disk->Image);

    if (Disk->VolumeSd)
    {
        ExFreePoolWithTag(Disk->VolumeSd, TAG_VHDMP);
        Disk->VolumeSd = NULL;
    }
    if (Disk->NonPnp)
    {
        ASSERT(!Disk->Lun);
        if (Disk->NonPnpLink.Buffer)
        {
            IoDeleteSymbolicLink(&Disk->NonPnpLink);
            VhdmpFreeString(&Disk->NonPnpLink);
        }
    }
    else
    {
        ExAcquireFastMutex(&Hba->Lock);
        ASSERT(Hba->LunInUse[Disk->Lun]);
        Hba->LunInUse[Disk->Lun] = FALSE;
        ExReleaseFastMutex(&Hba->Lock);
    }

    VhdmpFreeString(&Disk->DosPath);
    VhdmpFreeString(&Disk->HostVolume);
    VhdmpFreeString(&Disk->RelativePath);
    IoDeleteDevice(Disk->Common.Self);
}

static
NTSTATUS
VhdmpDetachDisk(
    _Inout_ PVHDMP_DISK Disk)
{
    PVHDMP_HBA Hba = Disk->Hba;
    LARGE_INTEGER Timeout;
    BOOLEAN Enumerated;

    PAGED_CODE();

    ExAcquireFastMutex(&Hba->Lock);
    if (!Disk->Present)
    {
        ExReleaseFastMutex(&Hba->Lock);
        return STATUS_DEVICE_NOT_READY;
    }
    Disk->Present = FALSE;
    Disk->Owner = NULL;
    RemoveEntryList(&Disk->Link);
    Enumerated = Disk->Enumerated;
    ExReleaseFastMutex(&Hba->Lock);

    if (!Enumerated)
    {
        VhdmpReleaseBacking(Disk);
        VhdmpDeleteDisk(Disk);
        return STATUS_SUCCESS;
    }

    IoInvalidateDeviceRelations(Hba->Pdo, BusRelations);
    Timeout.QuadPart = -10000LL * VHDMP_REMOVE_TIMEOUT_MS;
    if (KeWaitForSingleObject(&Disk->RemovedEvent, Executive, KernelMode, FALSE, &Timeout) == STATUS_TIMEOUT)
        DPRINT1("vhdmp: LUN %lu was not removed in time\n", Disk->Lun);
    return STATUS_SUCCESS;
}

static
NTSTATUS
VhdmpGetDeviceNumber(
    _In_ PDEVICE_OBJECT Pdo,
    _In_ const GUID *Interface,
    _Out_ PULONG DeviceNumber)
{
    STORAGE_DEVICE_NUMBER Number;
    PFILE_OBJECT FileObject;
    PDEVICE_OBJECT Device;
    UNICODE_STRING Name;
    IO_STATUS_BLOCK Iosb;
    KEVENT Event;
    PWSTR List;
    NTSTATUS Status;
    PIRP Irp;

    PAGED_CODE();

    Status = IoGetDeviceInterfaces(Interface, Pdo, 0, &List);
    if (!NT_SUCCESS(Status))
        return Status;
    if (!*List)
    {
        ExFreePool(List);
        return STATUS_NOT_FOUND;
    }
    RtlInitUnicodeString(&Name, List);
    Status = IoGetDeviceObjectPointer(&Name, FILE_READ_ATTRIBUTES, &FileObject, &Device);
    ExFreePool(List);
    if (!NT_SUCCESS(Status))
        return Status;

    KeInitializeEvent(&Event, NotificationEvent, FALSE);
    Irp = IoBuildDeviceIoControlRequest(IOCTL_STORAGE_GET_DEVICE_NUMBER, Device, NULL, 0,
                                        &Number, sizeof(Number), FALSE, &Event, &Iosb);
    if (!Irp)
    {
        ObDereferenceObject(FileObject);
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    IoGetNextIrpStackLocation(Irp)->FileObject = FileObject;
    Status = IoCallDriver(Device, Irp);
    if (Status == STATUS_PENDING)
    {
        KeWaitForSingleObject(&Event, Executive, KernelMode, FALSE, NULL);
        Status = Iosb.Status;
    }
    ObDereferenceObject(FileObject);
    if (NT_SUCCESS(Status))
        *DeviceNumber = Number.DeviceNumber;
    return Status;
}

static
NTSTATUS
VhdmpWaitForDevice(
    _Inout_ PVHDMP_DISK Disk)
{
    const GUID *Interface = Disk->IsDisk ? &VhdmpDiskInterface : &VhdmpCdRomInterface;
    LARGE_INTEGER Timeout;
    ULONG Waited, Number;
    NTSTATUS Status;

    PAGED_CODE();

    Timeout.QuadPart = -10000LL * 100;
    for (Waited = 0; Waited <= VHDMP_ATTACH_TIMEOUT_MS; Waited += 100)
    {
        Status = VhdmpGetDeviceNumber(Disk->Common.Self, Interface, &Number);
        if (NT_SUCCESS(Status))
        {
            ExAcquireFastMutex(&Disk->Hba->Lock);
            Disk->DeviceNumber = Number;
            ExReleaseFastMutex(&Disk->Hba->Lock);
            return STATUS_SUCCESS;
        }
        if (!Disk->Present)
            return STATUS_DEVICE_NOT_CONNECTED;
        KeWaitForSingleObject(&Disk->Hba->InterfaceArrival, Executive, KernelMode, FALSE, &Timeout);
    }
    return STATUS_IO_TIMEOUT;
}

static
NTSTATUS
VhdmpDefaultVolumeSd(
    _In_ PFILE_OBJECT FileObject,
    _Out_ PSECURITY_DESCRIPTOR *Result)
{
    SECURITY_DESCRIPTOR Absolute;
    PSECURITY_DESCRIPTOR FileSd = NULL, Relative = NULL;
    PACL Dacl = NULL, NewAcl = NULL;
    BOOLEAN Present = FALSE, Defaulted;
    PACE_HEADER Ace, Copy;
    ULONG Needed = 0, Index;
    HANDLE Handle;
    NTSTATUS Status;

    PAGED_CODE();

    *Result = NULL;
    Status = ObOpenObjectByPointer(FileObject, OBJ_KERNEL_HANDLE, NULL, READ_CONTROL, *IoFileObjectType, KernelMode, &Handle);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = ZwQuerySecurityObject(Handle, DACL_SECURITY_INFORMATION, NULL, 0, &Needed);
    if (Status == STATUS_BUFFER_TOO_SMALL && Needed)
    {
        FileSd = ExAllocatePoolWithTag(PagedPool, Needed, TAG_VHDMP);
        Status = FileSd ? ZwQuerySecurityObject(Handle, DACL_SECURITY_INFORMATION, FileSd, Needed, &Needed)
                        : STATUS_INSUFFICIENT_RESOURCES;
    }
    ZwClose(Handle);
    if (NT_SUCCESS(Status))
        Status = RtlGetDaclSecurityDescriptor(FileSd, &Present, &Dacl, &Defaulted);
    if (NT_SUCCESS(Status) && Present && Dacl)
    {
        NewAcl = ExAllocatePoolWithTag(PagedPool, Dacl->AclSize, TAG_VHDMP);
        Copy = ExAllocatePoolWithTag(PagedPool, MAXUSHORT, TAG_VHDMP);
        Status = (NewAcl && Copy) ? RtlCreateAcl(NewAcl, Dacl->AclSize, Dacl->AclRevision) : STATUS_INSUFFICIENT_RESOURCES;
        for (Index = 0; NT_SUCCESS(Status) && Index < Dacl->AceCount; Index++)
        {
            Status = RtlGetAce(Dacl, Index, (PVOID *)&Ace);
            if (!NT_SUCCESS(Status))
                break;
            RtlCopyMemory(Copy, Ace, Ace->AceSize);
            Copy->AceFlags &= ~INHERITED_ACE;
            Status = RtlAddAce(NewAcl, Dacl->AclRevision, MAXULONG, Copy, Copy->AceSize);
        }
        if (Copy)
            ExFreePoolWithTag(Copy, TAG_VHDMP);
    }
    if (NT_SUCCESS(Status))
        Status = RtlCreateSecurityDescriptor(&Absolute, SECURITY_DESCRIPTOR_REVISION);
    if (NT_SUCCESS(Status))
        Status = RtlSetOwnerSecurityDescriptor(&Absolute, SeExports->SeAliasAdminsSid, FALSE);
    if (NT_SUCCESS(Status))
        Status = RtlSetGroupSecurityDescriptor(&Absolute, SeExports->SeLocalSystemSid, FALSE);
    if (NT_SUCCESS(Status))
        Status = RtlSetDaclSecurityDescriptor(&Absolute, NewAcl != NULL, NewAcl, FALSE);
    if (NT_SUCCESS(Status))
    {
        Needed = 0;
        Status = RtlAbsoluteToSelfRelativeSD(&Absolute, NULL, &Needed);
        if (Status == STATUS_BUFFER_TOO_SMALL)
        {
            Relative = ExAllocatePoolWithTag(PagedPool, Needed, TAG_VHDMP);
            Status = Relative ? RtlAbsoluteToSelfRelativeSD(&Absolute, Relative, &Needed) : STATUS_INSUFFICIENT_RESOURCES;
        }
    }
    if (NewAcl)
        ExFreePoolWithTag(NewAcl, TAG_VHDMP);
    if (FileSd)
        ExFreePoolWithTag(FileSd, TAG_VHDMP);
    if (!NT_SUCCESS(Status))
    {
        if (Relative)
            ExFreePoolWithTag(Relative, TAG_VHDMP);
        return Status;
    }
    *Result = Relative;
    return STATUS_SUCCESS;
}

static
NTSTATUS
VhdmpCdRomSd(
    _Out_ PSECURITY_DESCRIPTOR *Result)
{
    static const ACCESS_MASK InteractiveAccess = 0x0013019F;
    SECURITY_DESCRIPTOR Absolute;
    PSECURITY_DESCRIPTOR Relative = NULL;
    PACL Dacl;
    ULONG Length, Needed = 0;
    NTSTATUS Status;

    PAGED_CODE();

    *Result = NULL;
    Length = sizeof(ACL) + 5 * FIELD_OFFSET(ACCESS_ALLOWED_ACE, SidStart) + RtlLengthSid(SeExports->SeWorldSid) +
             RtlLengthSid(SeExports->SeLocalSystemSid) + RtlLengthSid(SeExports->SeAliasAdminsSid) +
             RtlLengthSid(SeExports->SeRestrictedSid) + RtlLengthSid(SeExports->SeInteractiveSid);
    Dacl = ExAllocatePoolWithTag(PagedPool, Length, TAG_VHDMP);
    if (!Dacl)
        return STATUS_INSUFFICIENT_RESOURCES;
    Status = RtlCreateAcl(Dacl, Length, ACL_REVISION);
    if (NT_SUCCESS(Status))
        Status = RtlAddAccessAllowedAce(Dacl, ACL_REVISION, FILE_GENERIC_EXECUTE, SeExports->SeWorldSid);
    if (NT_SUCCESS(Status))
        Status = RtlAddAccessAllowedAce(Dacl, ACL_REVISION, FILE_ALL_ACCESS, SeExports->SeLocalSystemSid);
    if (NT_SUCCESS(Status))
        Status = RtlAddAccessAllowedAce(Dacl, ACL_REVISION, FILE_ALL_ACCESS, SeExports->SeAliasAdminsSid);
    if (NT_SUCCESS(Status))
        Status = RtlAddAccessAllowedAce(Dacl, ACL_REVISION, FILE_GENERIC_EXECUTE, SeExports->SeRestrictedSid);
    if (NT_SUCCESS(Status))
        Status = RtlAddAccessAllowedAce(Dacl, ACL_REVISION, InteractiveAccess, SeExports->SeInteractiveSid);
    if (NT_SUCCESS(Status))
        Status = RtlCreateSecurityDescriptor(&Absolute, SECURITY_DESCRIPTOR_REVISION);
    if (NT_SUCCESS(Status))
        Status = RtlSetOwnerSecurityDescriptor(&Absolute, SeExports->SeAliasAdminsSid, FALSE);
    if (NT_SUCCESS(Status))
        Status = RtlSetGroupSecurityDescriptor(&Absolute, SeExports->SeLocalSystemSid, FALSE);
    if (NT_SUCCESS(Status))
        Status = RtlSetDaclSecurityDescriptor(&Absolute, TRUE, Dacl, FALSE);
    if (NT_SUCCESS(Status))
    {
        Status = RtlAbsoluteToSelfRelativeSD(&Absolute, NULL, &Needed);
        if (Status == STATUS_BUFFER_TOO_SMALL)
        {
            Relative = ExAllocatePoolWithTag(PagedPool, Needed, TAG_VHDMP);
            Status = Relative ? RtlAbsoluteToSelfRelativeSD(&Absolute, Relative, &Needed) : STATUS_INSUFFICIENT_RESOURCES;
        }
    }
    ExFreePoolWithTag(Dacl, TAG_VHDMP);
    if (!NT_SUCCESS(Status))
    {
        if (Relative)
            ExFreePoolWithTag(Relative, TAG_VHDMP);
        return Status;
    }
    *Result = Relative;
    return STATUS_SUCCESS;
}

static
NTSTATUS
VhdmpSecureDevice(
    _In_ PDEVICE_OBJECT Device,
    _In_ PSECURITY_DESCRIPTOR Sd)
{
    SECURITY_INFORMATION Information = 0;
    BOOLEAN Present, Defaulted;
    HANDLE Handle;
    PSID Sid;
    PACL Acl;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(RtlValidSecurityDescriptor(Sd));

    if (NT_SUCCESS(RtlGetOwnerSecurityDescriptor(Sd, &Sid, &Defaulted)) && Sid)
        Information |= OWNER_SECURITY_INFORMATION;
    if (NT_SUCCESS(RtlGetGroupSecurityDescriptor(Sd, &Sid, &Defaulted)) && Sid)
        Information |= GROUP_SECURITY_INFORMATION;
    if (NT_SUCCESS(RtlGetDaclSecurityDescriptor(Sd, &Present, &Acl, &Defaulted)) && Present)
        Information |= DACL_SECURITY_INFORMATION;
    if (!Information)
        return STATUS_SUCCESS;
    Status = ObOpenObjectByPointer(Device, OBJ_KERNEL_HANDLE, NULL, WRITE_DAC | WRITE_OWNER, NULL, KernelMode,
                                   &Handle);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = ZwSetSecurityObject(Handle, Information, Sd);
    ZwClose(Handle);
    return Status;
}

static
NTSTATUS
VhdmpVolumeSd(
    _In_ PVHDMP_IMAGE Image,
    _In_ PVHDMP_ATTACH_INPUT Input,
    _Out_ PSECURITY_DESCRIPTOR *Result)
{
    PSECURITY_DESCRIPTOR Copy;

    PAGED_CODE();

    *Result = NULL;
    if (Input->Flags & VHDMP_ATTACH_NON_PNP)
        return STATUS_SUCCESS;
    if (!Input->SecurityDescriptorLength)
    {
        if (Input->Flags & VHDMP_ATTACH_NO_SECURITY_DESCRIPTOR)
            return Image->DeviceId == VHDMP_DEVICE_ISO ? VhdmpCdRomSd(Result) : STATUS_SUCCESS;
        return VhdmpDefaultVolumeSd(Image->FileObject, Result);
    }
    Copy = ExAllocatePoolWithTag(PagedPool, Input->SecurityDescriptorLength, TAG_VHDMP);
    if (!Copy)
        return STATUS_INSUFFICIENT_RESOURCES;
    RtlCopyMemory(Copy, (PUCHAR)Input + Input->SecurityDescriptorOffset, Input->SecurityDescriptorLength);
    *Result = Copy;
    return STATUS_SUCCESS;
}

static
NTSTATUS
VhdmpAttach(
    _In_ PVHDMP_HBA Hba,
    _Inout_ PVHDMP_HANDLE Handle,
    _In_ PVHDMP_ATTACH_INPUT Input)
{
    BOOLEAN NonPnp = (Input->Flags & VHDMP_ATTACH_NON_PNP) != 0;
    WCHAR DeviceBuffer[64], LinkBuffer[64];
    UNICODE_STRING DeviceName, SurfaceText;
    GUID SurfaceId = { 0 };
    HANDLE ThreadHandle;
    PDEVICE_OBJECT Pdo;
    PVHDMP_DISK Disk;
    PVHDMP_IMAGE Image = Handle->Image;
    BOOLEAN ReadOnly;
    NTSTATUS Status;
    ULONG Lun;

    PAGED_CODE();

    if (!Handle->Opened)
        return STATUS_INVALID_DEVICE_STATE;
    ASSERT(Image && Image->DeviceId == Handle->DeviceId);
    ReadOnly = (Input->Flags & VHDMP_ATTACH_READ_ONLY) != 0;
    if (ReadOnly)
    {
        if (!(Handle->AccessMask & (VHDMP_ACCESS_ATTACH_RO | VHDMP_ACCESS_ATTACH_RW)))
            return STATUS_ACCESS_DENIED;
    }
    else if (!(Handle->AccessMask & VHDMP_ACCESS_ATTACH_RW) || !Image->Writable)
    {
        return STATUS_ACCESS_DENIED;
    }
    if (!VhdmpImageChainComplete(Image))
        return STATUS_VHD_PARENT_VHD_NOT_FOUND;
    if (!Image->LogicalSectorSize || Image->VirtualSize < Image->LogicalSectorSize)
        return STATUS_VHD_INVALID_SIZE;

    ExAcquireFastMutex(&Hba->Lock);
    if (Handle->Disk && Handle->Disk->Present)
    {
        ExReleaseFastMutex(&Hba->Lock);
        return STATUS_SHARING_VIOLATION;
    }
    if (Handle->Disk)
    {
        ObDereferenceObject(Handle->Disk->Common.Self);
        Handle->Disk = NULL;
    }
    if (NonPnp)
    {
        ExReleaseFastMutex(&Hba->Lock);
        Lun = 0;
        Status = ExUuidCreate(&SurfaceId);
        if (!NT_SUCCESS(Status))
            return Status;
        Status = RtlStringFromGUID(&SurfaceId, &SurfaceText);
        if (!NT_SUCCESS(Status))
            return Status;
        RtlStringCbPrintfW(DeviceBuffer, sizeof(DeviceBuffer), L"\\Device\\VhdHardDisk%wZ", &SurfaceText);
        RtlStringCbPrintfW(LinkBuffer, sizeof(LinkBuffer), L"\\GLOBAL??\\VhdHardDisk%wZ", &SurfaceText);
        RtlFreeUnicodeString(&SurfaceText);
        RtlInitUnicodeString(&DeviceName, DeviceBuffer);
        Status = IoCreateDevice(Hba->Common.Self->DriverObject, sizeof(VHDMP_DISK), &DeviceName, FILE_DEVICE_DISK,
                                FILE_DEVICE_SECURE_OPEN | FILE_DEVICE_ALLOW_APPCONTAINER_TRAVERSAL, FALSE, &Pdo);
        if (!NT_SUCCESS(Status))
            return Status;
    }
    else
    {
        for (Lun = 1; Lun <= VHDMP_MAX_LUN && Hba->LunInUse[Lun]; Lun++);
        if (Lun > VHDMP_MAX_LUN)
        {
            ExReleaseFastMutex(&Hba->Lock);
            return STATUS_INSUFFICIENT_RESOURCES;
        }
        Hba->LunInUse[Lun] = TRUE;
        ExReleaseFastMutex(&Hba->Lock);

        Status = IoCreateDevice(Hba->Common.Self->DriverObject,
                                sizeof(VHDMP_DISK),
                                NULL,
                                FILE_DEVICE_MASS_STORAGE,
                                FILE_DEVICE_SECURE_OPEN | FILE_AUTOGENERATED_DEVICE_NAME,
                                FALSE,
                                &Pdo);
        if (!NT_SUCCESS(Status))
        {
            ExAcquireFastMutex(&Hba->Lock);
            Hba->LunInUse[Lun] = FALSE;
            ExReleaseFastMutex(&Hba->Lock);
            return Status;
        }
    }

    Disk = Pdo->DeviceExtension;
    RtlZeroMemory(Disk, sizeof(*Disk));
    Disk->Common.Type = VhdmpDiskExtension;
    Disk->Common.Self = Pdo;
    Disk->Hba = Hba;
    Disk->Lun = Lun;
    Disk->NonPnp = NonPnp;
    Disk->SurfaceId = SurfaceId;
    Disk->Flags = Input->Flags;
    Disk->IsDisk = Handle->DeviceId != VHDMP_DEVICE_ISO;
    Disk->ReadOnly = ReadOnly;
    Disk->DeviceId = Handle->DeviceId;
    Disk->Subtype = Image->Subtype;
    Disk->SectorSize = Image->LogicalSectorSize;
    Disk->PhysicalSectorSize = Image->PhysicalSectorSize;
    Disk->SectorCount = Image->VirtualSize / Image->LogicalSectorSize;
    Disk->DeviceNumber = MAXULONG;
    VhdmpImageReference(Image);
    Disk->Image = Image;
    if (!NonPnp)
    {
        Status = VhdmpVolumeSd(Image, Input, &Disk->VolumeSd);
        if (!NT_SUCCESS(Status))
            DPRINT1("vhdmp: no security for the volumes of LUN %lu: 0x%08lx\n", Lun, Status);
        if (!Disk->IsDisk && Disk->VolumeSd)
        {
            Status = VhdmpSecureDevice(Pdo, Disk->VolumeSd);
            if (!NT_SUCCESS(Status))
                DPRINT1("vhdmp: cannot secure the device of LUN %lu: 0x%08lx\n", Lun, Status);
        }
    }
    KeInitializeSpinLock(&Disk->QueueLock);
    InitializeListHead(&Disk->Queue);
    KeInitializeEvent(&Disk->QueueEvent, SynchronizationEvent, FALSE);
    KeInitializeEvent(&Disk->RemovedEvent, NotificationEvent, FALSE);

    Status = VhdmpCopyString(&Disk->DosPath, &Handle->DosPath);
    if (NT_SUCCESS(Status))
        Status = VhdmpCopyString(&Disk->HostVolume, &Handle->HostVolume);
    if (NT_SUCCESS(Status))
        Status = VhdmpCopyString(&Disk->RelativePath, &Handle->RelativePath);
    if (NT_SUCCESS(Status))
        Status = PsCreateSystemThread(&ThreadHandle, THREAD_ALL_ACCESS, NULL, NULL, NULL, VhdmpWorker, Disk);
    if (NT_SUCCESS(Status))
    {
        Status = ObReferenceObjectByHandle(ThreadHandle, SYNCHRONIZE, *PsThreadType, KernelMode, (PVOID *)&Disk->Worker, NULL);
        ZwClose(ThreadHandle);
    }
    if (!NT_SUCCESS(Status))
    {
        VhdmpReleaseBacking(Disk);
        VhdmpDeleteDisk(Disk);
        return Status;
    }

    Pdo->AlignmentRequirement = FILE_BYTE_ALIGNMENT;
    if (NonPnp)
    {
        UNICODE_STRING Link;

        Pdo->Flags |= DO_DIRECT_IO;
        RtlInitUnicodeString(&Link, LinkBuffer);
        Status = VhdmpCopyString(&Disk->NonPnpLink, &Link);
        if (NT_SUCCESS(Status))
        {
            Status = IoCreateSymbolicLink(&Disk->NonPnpLink, &DeviceName);
            if (!NT_SUCCESS(Status))
                VhdmpFreeString(&Disk->NonPnpLink);
        }
        if (!NT_SUCCESS(Status))
        {
            VhdmpReleaseBacking(Disk);
            VhdmpDeleteDisk(Disk);
            return Status;
        }
    }
    Pdo->Flags &= ~DO_DEVICE_INITIALIZING;

    ExAcquireFastMutex(&Hba->Lock);
    InsertTailList(&Hba->Disks, &Disk->Link);
    Disk->Present = TRUE;
    if (!(Input->Flags & VHDMP_ATTACH_PERMANENT_LIFETIME))
        Disk->Owner = Handle;
    ObReferenceObject(Pdo);
    Handle->Disk = Disk;
    ExReleaseFastMutex(&Hba->Lock);

    if (NonPnp)
        return STATUS_SUCCESS;
    IoInvalidateDeviceRelations(Hba->Pdo, BusRelations);

    Status = VhdmpWaitForDevice(Disk);
    if (NT_SUCCESS(Status) && !Disk->IsDisk && Disk->VolumeSd)
    {
        PDEVICE_OBJECT Top = IoGetAttachedDeviceReference(Pdo);
        NTSTATUS SecureStatus = STATUS_SUCCESS;

        if (Top != Pdo)
            SecureStatus = VhdmpSecureDevice(Top, Disk->VolumeSd);
        ObDereferenceObject(Top);
        if (!NT_SUCCESS(SecureStatus))
            DPRINT1("vhdmp: cannot secure the device stack of LUN %lu: 0x%08lx\n", Lun, SecureStatus);
    }
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("vhdmp: LUN %lu did not surface: 0x%08lx\n", Lun, Status);
        VhdmpDetachDisk(Disk);
        ExAcquireFastMutex(&Hba->Lock);
        if (Handle->Disk == Disk)
            Handle->Disk = NULL;
        ExReleaseFastMutex(&Hba->Lock);
        ObDereferenceObject(Pdo);
    }
    return Status;
}

static
NTSTATUS
VhdmpOpen(
    _Inout_ PVHDMP_HANDLE Handle,
    _In_ PIRP Irp,
    _In_ ULONG InputLength)
{
    PVHDMP_OPEN_INPUT Input = Irp->AssociatedIrp.SystemBuffer;
    PFILE_OBJECT FileObject;
    BOOLEAN Writable;
    NTSTATUS Status;

    PAGED_CODE();

    if (Handle->Opened || Handle->Blank)
        return STATUS_INVALID_DEVICE_STATE;
    if (InputLength < sizeof(*Input))
        return STATUS_INVALID_PARAMETER;
    if (Input->DeviceId != VHDMP_DEVICE_ISO && Input->DeviceId != VHDMP_DEVICE_VHD && Input->DeviceId != VHDMP_DEVICE_VHDX)
        return STATUS_INVALID_PARAMETER;
    if (Input->Flags & VHDMP_OPEN_BLANK)
    {
        if (Input->DeviceId == VHDMP_DEVICE_ISO)
            return STATUS_INVALID_PARAMETER;
        Status = ObReferenceObjectByHandle((HANDLE)(ULONG_PTR)Input->FileHandle, FILE_READ_DATA | DELETE, *IoFileObjectType,
                                           Irp->RequestorMode, (PVOID *)&FileObject, NULL);
        if (!NT_SUCCESS(Status))
            return Status;
        Status = ObOpenObjectByPointer(FileObject, OBJ_KERNEL_HANDLE, NULL, DELETE, *IoFileObjectType, KernelMode,
                                       &Handle->BlankFile);
        ObDereferenceObject(FileObject);
        if (!NT_SUCCESS(Status))
        {
            Handle->BlankFile = NULL;
            return Status;
        }
        Handle->DeviceId = Input->DeviceId;
        Handle->AccessMask = Input->AccessMask;
        Handle->Blank = TRUE;
        return STATUS_SUCCESS;
    }
    Writable = (Input->Flags & VHDMP_OPEN_WRITABLE) && Input->DeviceId != VHDMP_DEVICE_ISO;

    Status = VhdmpCaptureString(&Handle->DosPath, (PUCHAR)Input, InputLength, &Input->DosPath);
    if (NT_SUCCESS(Status))
        Status = VhdmpCaptureString(&Handle->HostVolume, (PUCHAR)Input, InputLength, &Input->HostVolume);
    if (NT_SUCCESS(Status))
        Status = VhdmpCaptureString(&Handle->RelativePath, (PUCHAR)Input, InputLength, &Input->RelativePath);
    if (NT_SUCCESS(Status))
    {
        Status = ObReferenceObjectByHandle((HANDLE)(ULONG_PTR)Input->FileHandle,
                                           FILE_READ_DATA | (Writable ? FILE_WRITE_DATA : 0),
                                           *IoFileObjectType,
                                           Irp->RequestorMode,
                                           (PVOID *)&FileObject,
                                           NULL);
    }
    if (NT_SUCCESS(Status))
    {
        Status = VhdmpImageOpen(FileObject, Input->DeviceId, Writable, &Handle->DosPath, &Handle->Image);
        ObDereferenceObject(FileObject);
    }
    if (!NT_SUCCESS(Status))
    {
        VhdmpFreeString(&Handle->DosPath);
        VhdmpFreeString(&Handle->HostVolume);
        VhdmpFreeString(&Handle->RelativePath);
        Handle->Image = NULL;
        return Status;
    }

    Handle->DeviceId = Input->DeviceId;
    Handle->AccessMask = Input->AccessMask;
    Handle->Opened = TRUE;
    return STATUS_SUCCESS;
}

static
NTSTATUS
VhdmpGetParent(
    _In_ PVHDMP_HANDLE Handle,
    _In_ PIRP Irp,
    _In_ ULONG OutputLength,
    _Out_ PULONG_PTR Information)
{
    PVHDMP_GET_PARENT_OUTPUT Output = Irp->AssociatedIrp.SystemBuffer;
    PVHDMP_IMAGE Image;
    ULONG Size, Index;
    PUCHAR Text;

    PAGED_CODE();

    if (!Handle->Opened)
        return STATUS_INVALID_DEVICE_STATE;
    if (OutputLength < sizeof(*Output))
        return STATUS_BUFFER_TOO_SMALL;

    RtlZeroMemory(Output, sizeof(*Output));
    *Information = sizeof(*Output);
    Image = VhdmpImageUnresolved(Handle->Image);
    if (!Image)
        return STATUS_SUCCESS;

    ASSERT(Image->LocatorCount <= VHDMP_MAX_LOCATORS);
    Size = sizeof(*Output) + Image->Path.Length;
    for (Index = 0; Index < Image->LocatorCount; Index++)
        Size += Image->Locator[Index].Length;
    Output->NeedsParent = TRUE;
    Output->DeviceId = Image->DeviceId;
    Output->Size = Size;
    Output->LocatorCount = Image->LocatorCount;
    if (OutputLength < Size)
        return STATUS_BUFFER_OVERFLOW;

    Text = (PUCHAR)(Output + 1);
    Output->ChildPath.Offset = (ULONG)(Text - (PUCHAR)Output);
    Output->ChildPath.Length = Image->Path.Length;
    RtlCopyMemory(Text, Image->Path.Buffer, Image->Path.Length);
    Text += Image->Path.Length;
    for (Index = 0; Index < Image->LocatorCount; Index++)
    {
        Output->Locators[Index].Kind = Image->LocatorKind[Index];
        Output->Locators[Index].Path.Offset = (ULONG)(Text - (PUCHAR)Output);
        Output->Locators[Index].Path.Length = Image->Locator[Index].Length;
        RtlCopyMemory(Text, Image->Locator[Index].Buffer, Image->Locator[Index].Length);
        Text += Image->Locator[Index].Length;
    }
    ASSERT((ULONG)(Text - (PUCHAR)Output) == Size);
    *Information = Size;
    return STATUS_SUCCESS;
}

static
NTSTATUS
VhdmpOpenParentImage(
    _In_ ULONG64 FileHandle,
    _In_ KPROCESSOR_MODE RequestorMode,
    _In_opt_ PCUNICODE_STRING Path,
    _Out_ PVHDMP_IMAGE *Image)
{
    PFILE_OBJECT FileObject;
    ULONG DeviceId;
    NTSTATUS Status;

    PAGED_CODE();

    *Image = NULL;
    Status = ObReferenceObjectByHandle((HANDLE)(ULONG_PTR)FileHandle, FILE_READ_DATA, *IoFileObjectType,
                                       RequestorMode, (PVOID *)&FileObject, NULL);
    if (!NT_SUCCESS(Status))
        return Status;
    DeviceId = VhdmpImageProbeType(FileObject);
    if (DeviceId)
        Status = VhdmpImageOpen(FileObject, DeviceId, FALSE, Path, Image);
    else
        Status = STATUS_FILE_CORRUPT_ERROR;
    ObDereferenceObject(FileObject);
    return Status;
}

static
NTSTATUS
VhdmpAddParent(
    _Inout_ PVHDMP_HANDLE Handle,
    _In_ PIRP Irp,
    _In_ ULONG InputLength)
{
    PVHDMP_ADD_PARENT_INPUT Input = Irp->AssociatedIrp.SystemBuffer;
    PVHDMP_IMAGE Child, Parent, Link;
    UNICODE_STRING Path;
    ULONG Depth = 0;
    NTSTATUS Status;

    PAGED_CODE();

    if (!Handle->Opened)
        return STATUS_INVALID_DEVICE_STATE;
    if (InputLength < sizeof(*Input))
        return STATUS_INVALID_PARAMETER;
    Child = VhdmpImageUnresolved(Handle->Image);
    if (!Child)
        return STATUS_INVALID_DEVICE_STATE;
    for (Link = Handle->Image; Link; Link = Link->Parent)
        Depth++;
    if (Depth >= VHDMP_MAX_CHAIN)
        return STATUS_VIRTUAL_DISK_LIMITATION;

    Status = VhdmpCaptureString(&Path, (PUCHAR)Input, InputLength, &Input->DosPath);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = VhdmpOpenParentImage(Input->FileHandle, Irp->RequestorMode, &Path, &Parent);
    if (NT_SUCCESS(Status))
    {
        Status = VhdmpImageSetParent(Child, Parent, &Path);
        VhdmpImageRelease(Parent);
    }
    VhdmpFreeString(&Path);
    return Status;
}

static
BOOLEAN
VhdmpCreateInputValid(
    _In_ PVHDMP_CREATE_INPUT Input)
{
    ULONG Logical = Input->LogicalSectorSize, Physical = Input->PhysicalSectorSize;

    if (Input->Subtype != VHDMP_SUBTYPE_FIXED && Input->Subtype != VHDMP_SUBTYPE_DYNAMIC &&
        Input->Subtype != VHDMP_SUBTYPE_DIFFERENCING)
    {
        return FALSE;
    }
    if ((Input->Subtype == VHDMP_SUBTYPE_DIFFERENCING) != (Input->ParentHandle != 0))
        return FALSE;
    if (Input->BlockSize & (Input->BlockSize - 1))
        return FALSE;
    if (Input->DeviceId == VHDMP_DEVICE_VHD)
    {
        if ((Logical && Logical != 512) || (Physical && Physical != 512))
            return FALSE;
        if (Input->BlockSize && Input->BlockSize != 512 * 1024 && Input->BlockSize != 2 * VHDMP_MB)
            return FALSE;
        Logical = 512;
        if (Input->Subtype != VHDMP_SUBTYPE_DIFFERENCING && Input->VirtualSize > VHDMP_VHD_MAX_SIZE)
            return FALSE;
    }
    else if (Input->DeviceId == VHDMP_DEVICE_VHDX)
    {
        if ((Logical && Logical != 512 && Logical != 4096) || (Physical && Physical != 512 && Physical != 4096))
            return FALSE;
        if (Input->BlockSize && (Input->BlockSize < VHDMP_MB || Input->BlockSize > 256 * VHDMP_MB))
            return FALSE;
        if (!Logical)
            Logical = 512;
        if (Input->Subtype != VHDMP_SUBTYPE_DIFFERENCING && Input->VirtualSize > VHDMP_VHDX_MAX_SIZE)
            return FALSE;
    }
    else
    {
        return FALSE;
    }
    if (Input->Subtype != VHDMP_SUBTYPE_DIFFERENCING &&
        (Input->VirtualSize < VHDMP_MIN_SIZE || Input->VirtualSize % Logical))
    {
        return FALSE;
    }
    return TRUE;
}

static
NTSTATUS
VhdmpCreate(
    _In_ PIRP Irp,
    _In_ ULONG InputLength)
{
    PVHDMP_CREATE_INPUT Input = Irp->AssociatedIrp.SystemBuffer;
    UNICODE_STRING Absolute, Relative, Volume;
    PVHDMP_IMAGE Parent = NULL;
    PFILE_OBJECT FileObject;
    NTSTATUS Status;
    ULONG Index;

    PAGED_CODE();

    if (InputLength < sizeof(*Input) || !VhdmpCreateInputValid(Input))
        return STATUS_INVALID_PARAMETER;

    RtlInitEmptyUnicodeString(&Absolute, NULL, 0);
    RtlInitEmptyUnicodeString(&Relative, NULL, 0);
    RtlInitEmptyUnicodeString(&Volume, NULL, 0);
    Status = VhdmpCaptureString(&Absolute, (PUCHAR)Input, InputLength, &Input->ParentAbsolutePath);
    if (NT_SUCCESS(Status))
        Status = VhdmpCaptureString(&Relative, (PUCHAR)Input, InputLength, &Input->ParentRelativePath);
    if (NT_SUCCESS(Status))
        Status = VhdmpCaptureString(&Volume, (PUCHAR)Input, InputLength, &Input->ParentVolumePath);
    if (NT_SUCCESS(Status) && Input->ParentHandle)
    {
        Status = VhdmpOpenParentImage(Input->ParentHandle, Irp->RequestorMode, NULL, &Parent);
        if (NT_SUCCESS(Status) && Parent->DeviceId != Input->DeviceId)
            Status = STATUS_VHD_INVALID_TYPE;
        else if (NT_SUCCESS(Status) && Input->VirtualSize && Input->VirtualSize != Parent->VirtualSize)
            Status = STATUS_INVALID_PARAMETER;
    }
    if (NT_SUCCESS(Status))
    {
        for (Index = 0; Index < sizeof(GUID) && !((PUCHAR)&Input->UniqueId)[Index]; Index++);
        if (Index == sizeof(GUID))
            Status = ExUuidCreate(&Input->UniqueId);
    }
    if (NT_SUCCESS(Status))
    {
        Status = ObReferenceObjectByHandle((HANDLE)(ULONG_PTR)Input->FileHandle, FILE_READ_DATA | FILE_WRITE_DATA,
                                           *IoFileObjectType, Irp->RequestorMode, (PVOID *)&FileObject, NULL);
    }
    if (NT_SUCCESS(Status))
    {
        Status = VhdmpImageCreate(FileObject, Input, Parent, &Absolute, &Relative, &Volume);
        ObDereferenceObject(FileObject);
    }
    if (Parent)
        VhdmpImageRelease(Parent);
    VhdmpFreeString(&Absolute);
    VhdmpFreeString(&Relative);
    VhdmpFreeString(&Volume);
    return Status;
}

static
PVHDMP_DISK
VhdmpFindVisibleDisk(
    _In_ PVHDMP_HBA Hba,
    _In_ PVHDMP_HANDLE Handle)
{
    PLIST_ENTRY Link;
    PVHDMP_DISK Disk;
    PVOID FsContext;

    ASSERT(Handle->Opened && Handle->Image);

    if (Handle->Disk && Handle->Disk->Present)
        return Handle->Disk;
    FsContext = Handle->Image->FileObject->FsContext;
    for (Link = Hba->Disks.Flink; Link != &Hba->Disks; Link = Link->Flink)
    {
        Disk = CONTAINING_RECORD(Link, VHDMP_DISK, Link);
        ASSERT(Disk->Present && Disk->Image);
        if (Disk->Image->FileObject->FsContext == FsContext && (Disk->DeviceNumber != MAXULONG || Disk->NonPnp))
            return Disk;
    }
    return NULL;
}

static
PVHDMP_DISK
VhdmpFindDetachableDisk(
    _In_ PVHDMP_HBA Hba,
    _In_ PVHDMP_HANDLE Handle)
{
    PLIST_ENTRY Link;
    PVHDMP_DISK Disk;
    PVOID FsContext;

    ASSERT(Handle->Opened && Handle->Image);

    if (Handle->Disk && Handle->Disk->Present && Handle->Disk->Owner == Handle)
        return Handle->Disk;
    FsContext = Handle->Image->FileObject->FsContext;
    for (Link = Hba->Disks.Flink; Link != &Hba->Disks; Link = Link->Flink)
    {
        Disk = CONTAINING_RECORD(Link, VHDMP_DISK, Link);
        ASSERT(Disk->Present && Disk->Image);
        if (Disk->Image->FileObject->FsContext == FsContext && !Disk->Owner)
            return Disk;
    }
    return NULL;
}

static
NTSTATUS
VhdmpQuery(
    _In_ PVHDMP_HBA Hba,
    _In_ PVHDMP_HANDLE Handle,
    _In_ PIRP Irp,
    _In_ ULONG OutputLength,
    _Out_ PULONG_PTR Information)
{
    PVHDMP_QUERY_OUTPUT Query = Irp->AssociatedIrp.SystemBuffer;
    PUNICODE_STRING ParentPath;
    PVHDMP_DISK Disk;

    PAGED_CODE();

    if (OutputLength < sizeof(*Query))
        return STATUS_BUFFER_TOO_SMALL;
    RtlZeroMemory(Query, sizeof(*Query));
    if (Handle->Blank)
    {
        Query->Blank = TRUE;
        Query->DeviceId = Handle->DeviceId;
        Query->AccessMask = Handle->AccessMask;
        *Information = sizeof(*Query);
        return STATUS_SUCCESS;
    }
    if (!Handle->Opened)
        return STATUS_INVALID_DEVICE_STATE;

    VhdmpImageQuery(Handle->Image, Query);
    Query->AccessMask = Handle->AccessMask;
    ExAcquireFastMutex(&Hba->Lock);
    Disk = VhdmpFindVisibleDisk(Hba, Handle);
    if (Disk && (Disk->DeviceNumber != MAXULONG || Disk->NonPnp))
    {
        Query->Attached = TRUE;
        Query->DeviceNumber = Disk->DeviceNumber;
        Query->Flags = Disk->Flags;
        Query->NonPnp = Disk->NonPnp;
        Query->SurfaceId = Disk->SurfaceId;
    }
    ExReleaseFastMutex(&Hba->Lock);

    ParentPath = &Handle->Image->ParentPath;
    Query->ParentPath.Length = ParentPath->Length;
    Query->DosPath.Length = Handle->DosPath.Length;
    *Information = sizeof(*Query);
    if (OutputLength - sizeof(*Query) >= (ULONG)ParentPath->Length + Handle->DosPath.Length)
    {
        Query->ParentPath.Offset = sizeof(*Query);
        RtlCopyMemory((PUCHAR)Query + Query->ParentPath.Offset, ParentPath->Buffer, ParentPath->Length);
        Query->DosPath.Offset = sizeof(*Query) + ParentPath->Length;
        RtlCopyMemory((PUCHAR)Query + Query->DosPath.Offset, Handle->DosPath.Buffer, Handle->DosPath.Length);
        *Information += ParentPath->Length + Handle->DosPath.Length;
    }
    return STATUS_SUCCESS;
}

static
NTSTATUS
VhdmpEnumerate(
    _In_ PVHDMP_HBA Hba,
    _In_ PIRP Irp,
    _In_ ULONG OutputLength,
    _Out_ PULONG_PTR Information)
{
    PVHDMP_ENUMERATE_OUTPUT Output = Irp->AssociatedIrp.SystemBuffer;
    PVHDMP_ENUMERATE_ENTRY Entry;
    PLIST_ENTRY Link;
    PVHDMP_DISK Disk;
    ULONG Count = 0, Size, Strings;
    PUCHAR Text;

    PAGED_CODE();

    if (OutputLength < FIELD_OFFSET(VHDMP_ENUMERATE_OUTPUT, Entries))
        return STATUS_BUFFER_TOO_SMALL;

    ExAcquireFastMutex(&Hba->Lock);
    Strings = 0;
    for (Link = Hba->Disks.Flink; Link != &Hba->Disks; Link = Link->Flink)
    {
        Disk = CONTAINING_RECORD(Link, VHDMP_DISK, Link);
        if (Disk->DeviceNumber == MAXULONG && !Disk->NonPnp)
            continue;
        Count++;
        Strings += Disk->DosPath.Length + Disk->HostVolume.Length + Disk->RelativePath.Length;
    }
    Size = FIELD_OFFSET(VHDMP_ENUMERATE_OUTPUT, Entries) + Count * sizeof(VHDMP_ENUMERATE_ENTRY) + Strings;
    Output->Count = Count;
    Output->Size = Size;
    if (OutputLength < Size)
    {
        ExReleaseFastMutex(&Hba->Lock);
        *Information = FIELD_OFFSET(VHDMP_ENUMERATE_OUTPUT, Entries);
        return STATUS_BUFFER_OVERFLOW;
    }

    Entry = Output->Entries;
    Text = (PUCHAR)&Output->Entries[Count];
    for (Link = Hba->Disks.Flink; Link != &Hba->Disks; Link = Link->Flink)
    {
        Disk = CONTAINING_RECORD(Link, VHDMP_DISK, Link);
        if (Disk->DeviceNumber == MAXULONG && !Disk->NonPnp)
            continue;
        RtlZeroMemory(Entry, sizeof(*Entry));
        Entry->DeviceNumber = Disk->DeviceNumber;
        Entry->Flags = Disk->Flags;
        Entry->DeviceType = Disk->IsDisk ? FILE_DEVICE_DISK : FILE_DEVICE_CD_ROM;
        Entry->DeviceId = Disk->DeviceId;
        Entry->Subtype = Disk->Subtype;
        Entry->NonPnp = Disk->NonPnp;
        Entry->DosPath.Offset = (ULONG)(Text - (PUCHAR)Output);
        Entry->DosPath.Length = Disk->DosPath.Length;
        RtlCopyMemory(Text, Disk->DosPath.Buffer, Disk->DosPath.Length);
        Text += Disk->DosPath.Length;
        Entry->HostVolume.Offset = (ULONG)(Text - (PUCHAR)Output);
        Entry->HostVolume.Length = Disk->HostVolume.Length;
        RtlCopyMemory(Text, Disk->HostVolume.Buffer, Disk->HostVolume.Length);
        Text += Disk->HostVolume.Length;
        Entry->RelativePath.Offset = (ULONG)(Text - (PUCHAR)Output);
        Entry->RelativePath.Length = Disk->RelativePath.Length;
        RtlCopyMemory(Text, Disk->RelativePath.Buffer, Disk->RelativePath.Length);
        Text += Disk->RelativePath.Length;
        Entry++;
    }
    ExReleaseFastMutex(&Hba->Lock);
    ASSERT((ULONG)(Text - (PUCHAR)Output) == Size);
    *Information = Size;
    return STATUS_SUCCESS;
}

static
NTSTATUS
VhdmpDetachDevice(
    _In_ PVHDMP_HBA Hba,
    _In_ PIRP Irp,
    _In_ ULONG InputLength)
{
    PVHDMP_DETACH_DEVICE_INPUT Input = Irp->AssociatedIrp.SystemBuffer;
    PDEVICE_OBJECT Base;
    PFILE_OBJECT FileObject;
    PVHDMP_DISK Disk = NULL;
    PLIST_ENTRY Link;
    NTSTATUS Status;

    PAGED_CODE();

    if (InputLength < sizeof(*Input))
        return STATUS_INVALID_PARAMETER;
    Status = ObReferenceObjectByHandle((HANDLE)(ULONG_PTR)Input->DeviceHandle, FILE_READ_DATA, *IoFileObjectType,
                                       Irp->RequestorMode, (PVOID *)&FileObject, NULL);
    if (!NT_SUCCESS(Status))
        return Status;
    Base = IoGetDeviceAttachmentBaseRef(FileObject->DeviceObject);
    ObDereferenceObject(FileObject);

    ExAcquireFastMutex(&Hba->Lock);
    for (Link = Hba->Disks.Flink; Link != &Hba->Disks; Link = Link->Flink)
    {
        if (CONTAINING_RECORD(Link, VHDMP_DISK, Link)->Common.Self == Base)
        {
            Disk = CONTAINING_RECORD(Link, VHDMP_DISK, Link);
            break;
        }
    }
    ExReleaseFastMutex(&Hba->Lock);

    Status = Disk ? VhdmpDetachDisk(Disk) : STATUS_INVALID_DEVICE_REQUEST;
    ObDereferenceObject(Base);
    return Status;
}

static
NTSTATUS
VhdmpControlDeviceControl(
    _In_ PVHDMP_CONTROL Control,
    _In_ PIRP Irp)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    PVHDMP_HANDLE Handle = Stack->FileObject->FsContext;
    ULONG InputLength = Stack->Parameters.DeviceIoControl.InputBufferLength;
    ULONG OutputLength = Stack->Parameters.DeviceIoControl.OutputBufferLength;
    PVHDMP_HBA Hba = Control->Hba;
    ULONG_PTR Information = 0;
    PVHDMP_DISK Disk;
    NTSTATUS Status;

    PAGED_CODE();

    if (!Handle || !Hba)
        return VhdmpCompleteIrp(Irp, STATUS_INVALID_DEVICE_STATE, 0);

    KeWaitForSingleObject(&Handle->Busy, Executive, KernelMode, FALSE, NULL);
    switch (Stack->Parameters.DeviceIoControl.IoControlCode)
    {
        case IOCTL_VHDMP_OPEN:
            Status = VhdmpOpen(Handle, Irp, InputLength);
            break;

        case IOCTL_VHDMP_ATTACH:
            if (InputLength < sizeof(VHDMP_ATTACH_INPUT))
            {
                Status = STATUS_INVALID_PARAMETER;
                break;
            }
            {
                PVHDMP_ATTACH_INPUT Attach = Irp->AssociatedIrp.SystemBuffer;

                if (Attach->SecurityDescriptorLength &&
                    (Attach->SecurityDescriptorOffset < sizeof(*Attach) || Attach->SecurityDescriptorOffset > InputLength ||
                     Attach->SecurityDescriptorLength > InputLength - Attach->SecurityDescriptorOffset ||
                     !RtlValidRelativeSecurityDescriptor((PUCHAR)Attach + Attach->SecurityDescriptorOffset,
                                                         Attach->SecurityDescriptorLength, 0)))
                {
                    Status = STATUS_INVALID_SECURITY_DESCR;
                    break;
                }
            }
            Status = VhdmpAttach(Hba, Handle, Irp->AssociatedIrp.SystemBuffer);
            break;

        case IOCTL_VHDMP_DETACH:
            if (!(Handle->AccessMask & VHDMP_ACCESS_DETACH))
            {
                Status = STATUS_ACCESS_DENIED;
                break;
            }
            if (!Handle->Opened)
            {
                Status = STATUS_INVALID_DEVICE_STATE;
                break;
            }
            ExAcquireFastMutex(&Hba->Lock);
            Disk = VhdmpFindDetachableDisk(Hba, Handle);
            if (Disk)
                ObReferenceObject(Disk->Common.Self);
            ExReleaseFastMutex(&Hba->Lock);
            if (!Disk)
            {
                Status = STATUS_DEVICE_NOT_READY;
                break;
            }
            Status = VhdmpDetachDisk(Disk);
            if (NT_SUCCESS(Status))
            {
                ExAcquireFastMutex(&Hba->Lock);
                if (Handle->Disk == Disk)
                {
                    Handle->Disk = NULL;
                    ObDereferenceObject(Disk->Common.Self);
                }
                ExReleaseFastMutex(&Hba->Lock);
            }
            ObDereferenceObject(Disk->Common.Self);
            break;

        case IOCTL_VHDMP_QUERY:
            Status = VhdmpQuery(Hba, Handle, Irp, OutputLength, &Information);
            break;

        case IOCTL_VHDMP_GET_PARENT:
            Status = VhdmpGetParent(Handle, Irp, OutputLength, &Information);
            break;

        case IOCTL_VHDMP_ADD_PARENT:
            Status = VhdmpAddParent(Handle, Irp, InputLength);
            break;

        case IOCTL_VHDMP_CREATE:
            Status = VhdmpCreate(Irp, InputLength);
            break;

        case IOCTL_VHDMP_ENUMERATE:
            Status = VhdmpEnumerate(Hba, Irp, OutputLength, &Information);
            break;

        case IOCTL_VHDMP_DETACH_DEVICE:
            Status = VhdmpDetachDevice(Hba, Irp, InputLength);
            break;

        default:
            Status = STATUS_INVALID_DEVICE_REQUEST;
            break;
    }
    KeSetEvent(&Handle->Busy, IO_NO_INCREMENT, FALSE);
    return VhdmpCompleteIrp(Irp, Status, Information);
}

static
NTSTATUS
VhdmpControlDispatch(
    _In_ PVHDMP_CONTROL Control,
    _In_ PIRP Irp)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    PVHDMP_HANDLE Handle;
    PVHDMP_DISK Disk;
    BOOLEAN Owner;

    PAGED_CODE();

    if (!Stack->FileObject)
        return VhdmpCompleteIrp(Irp, STATUS_INVALID_DEVICE_REQUEST, 0);

    switch (Stack->MajorFunction)
    {
        case IRP_MJ_CREATE:
            if (Stack->FileObject->FileName.Length)
                return VhdmpCompleteIrp(Irp, STATUS_OBJECT_NAME_NOT_FOUND, 0);
            if (!Control->Hba)
                return VhdmpCompleteIrp(Irp, STATUS_NO_SUCH_DEVICE, 0);
            Handle = ExAllocatePoolZero(NonPagedPool, sizeof(*Handle), TAG_VHDMP);
            if (!Handle)
                return VhdmpCompleteIrp(Irp, STATUS_INSUFFICIENT_RESOURCES, 0);
            KeInitializeEvent(&Handle->Busy, SynchronizationEvent, TRUE);
            Stack->FileObject->FsContext = Handle;
            return VhdmpCompleteIrp(Irp, STATUS_SUCCESS, FILE_OPENED);

        case IRP_MJ_CLEANUP:
            Handle = Stack->FileObject->FsContext;
            if (Handle && Handle->Blank && Handle->BlankFile)
            {
                FILE_DISPOSITION_INFORMATION Disposition;
                IO_STATUS_BLOCK Iosb;

                Disposition.DeleteFile = TRUE;
                if (!NT_SUCCESS(ZwSetInformationFile(Handle->BlankFile, &Iosb, &Disposition, sizeof(Disposition),
                                                     FileDispositionInformation)))
                {
                    DPRINT1("vhdmp: the blank file was not deleted\n");
                }
                ZwClose(Handle->BlankFile);
                Handle->BlankFile = NULL;
            }
            if (Handle && Control->Hba)
            {
                ExAcquireFastMutex(&Control->Hba->Lock);
                Disk = Handle->Disk;
                Owner = Disk && Disk->Owner == Handle;
                if (Owner)
                    ObReferenceObject(Disk->Common.Self);
                ExReleaseFastMutex(&Control->Hba->Lock);
                if (Owner)
                {
                    VhdmpDetachDisk(Disk);
                    ObDereferenceObject(Disk->Common.Self);
                }
            }
            return VhdmpCompleteIrp(Irp, STATUS_SUCCESS, 0);

        case IRP_MJ_CLOSE:
            Handle = Stack->FileObject->FsContext;
            if (Handle)
            {
                if (Handle->Disk)
                    ObDereferenceObject(Handle->Disk->Common.Self);
                if (Handle->Image)
                    VhdmpImageRelease(Handle->Image);
                if (Handle->BlankFile)
                    ZwClose(Handle->BlankFile);
                VhdmpFreeString(&Handle->DosPath);
                VhdmpFreeString(&Handle->HostVolume);
                VhdmpFreeString(&Handle->RelativePath);
                ExFreePoolWithTag(Handle, TAG_VHDMP);
                Stack->FileObject->FsContext = NULL;
            }
            return VhdmpCompleteIrp(Irp, STATUS_SUCCESS, 0);

        case IRP_MJ_DEVICE_CONTROL:
            return VhdmpControlDeviceControl(Control, Irp);

        default:
            return VhdmpCompleteIrp(Irp, STATUS_INVALID_DEVICE_REQUEST, 0);
    }
}

static
NTSTATUS
VhdmpHbaDeviceControl(
    _In_ PVHDMP_HBA Hba,
    _In_ PIRP Irp)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    PSCSI_PASS_THROUGH Spt = Irp->AssociatedIrp.SystemBuffer;
    ULONG_PTR Information = 0;
    PVHDMP_DISK Disk = NULL;
    PLIST_ENTRY Link;
    NTSTATUS Status;

    PAGED_CODE();

    switch (Stack->Parameters.DeviceIoControl.IoControlCode)
    {
        case IOCTL_SCSI_GET_INQUIRY_DATA:
            Status = VhdmpAdapterInquiryData(Hba, Irp, &Information);
            break;

        case IOCTL_SCSI_GET_CAPABILITIES:
            Status = VhdmpAdapterCapabilities(Irp, &Information);
            break;

        case IOCTL_SCSI_PASS_THROUGH:
        case IOCTL_SCSI_PASS_THROUGH_DIRECT:
            if (Stack->Parameters.DeviceIoControl.InputBufferLength < FIELD_OFFSET(SCSI_PASS_THROUGH, CdbLength))
            {
                Status = STATUS_INVALID_PARAMETER;
                break;
            }
            ExAcquireFastMutex(&Hba->Lock);
            for (Link = Hba->Disks.Flink; Link != &Hba->Disks; Link = Link->Flink)
            {
                PVHDMP_DISK Candidate = CONTAINING_RECORD(Link, VHDMP_DISK, Link);

                if (!Candidate->NonPnp && !Spt->PathId && !Spt->TargetId && Candidate->Lun == Spt->Lun)
                {
                    Disk = Candidate;
                    ObReferenceObject(Disk->Common.Self);
                    break;
                }
            }
            ExReleaseFastMutex(&Hba->Lock);
            if (!Disk)
            {
                Status = STATUS_NO_SUCH_DEVICE;
                break;
            }
            Status = Disk->Claimed ? STATUS_INVALID_DEVICE_REQUEST : VhdmpPassThrough(Disk, Irp, &Information);
            ObDereferenceObject(Disk->Common.Self);
            break;

        default:
            Status = STATUS_INVALID_DEVICE_REQUEST;
            break;
    }
    return VhdmpCompleteIrp(Irp, Status, Information);
}

static
NTSTATUS
VhdmpDiskDeviceControl(
    _In_ PVHDMP_DISK Disk,
    _In_ PIRP Irp)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    ULONG_PTR Information = 0;
    PSCSI_ADDRESS Address;
    NTSTATUS Status;

    switch (Stack->Parameters.DeviceIoControl.IoControlCode)
    {
        case IOCTL_STORAGE_QUERY_PROPERTY:
            Status = VhdmpQueryStorageProperty(Disk, Irp, &Information);
            return VhdmpCompleteIrp(Irp, Status, Information);

        case IOCTL_SCSI_PASS_THROUGH:
        case IOCTL_SCSI_PASS_THROUGH_DIRECT:
        case IOCTL_SCSI_PASS_THROUGH_EX:
        case IOCTL_SCSI_PASS_THROUGH_DIRECT_EX:
            Status = VhdmpPassThrough(Disk, Irp, &Information);
            return VhdmpCompleteIrp(Irp, Status, Information);

        case IOCTL_SCSI_GET_ADDRESS:
            if (Stack->Parameters.DeviceIoControl.OutputBufferLength < sizeof(SCSI_ADDRESS))
                return VhdmpCompleteIrp(Irp, STATUS_BUFFER_TOO_SMALL, 0);
            Address = Irp->AssociatedIrp.SystemBuffer;
            Address->Length = sizeof(SCSI_ADDRESS);
            Address->PortNumber = (UCHAR)Disk->Hba->PortNumber;
            Address->PathId = 0;
            Address->TargetId = 0;
            Address->Lun = (UCHAR)Disk->Lun;
            return VhdmpCompleteIrp(Irp, STATUS_SUCCESS, sizeof(SCSI_ADDRESS));

        default:
            return VhdmpCompleteIrp(Irp, STATUS_INVALID_DEVICE_REQUEST, 0);
    }
}

static
NTSTATUS
VhdmpCheckCreate(
    _In_ PVHDMP_DISK Disk,
    _In_ PIRP Irp)
{
    PIO_SECURITY_CONTEXT Context = IoGetCurrentIrpStackLocation(Irp)->Parameters.Create.SecurityContext;
    ACCESS_MASK Granted;
    NTSTATUS Status = STATUS_SUCCESS;
    BOOLEAN Allowed;

    PAGED_CODE();

    if (Disk->IsDisk || !Disk->VolumeSd || Irp->RequestorMode == KernelMode || !Context || !Context->AccessState)
        return STATUS_SUCCESS;
    SeLockSubjectContext(&Context->AccessState->SubjectSecurityContext);
    Allowed = SeAccessCheck(Disk->VolumeSd, &Context->AccessState->SubjectSecurityContext, TRUE, Context->DesiredAccess, 0,
                            NULL, IoGetFileObjectGenericMapping(), UserMode, &Granted, &Status);
    SeUnlockSubjectContext(&Context->AccessState->SubjectSecurityContext);
    return Allowed ? STATUS_SUCCESS : Status;
}

static
NTSTATUS
VhdmpDiskScsi(
    _In_ PVHDMP_DISK Disk,
    _In_ PIRP Irp)
{
    PSCSI_REQUEST_BLOCK Srb = IoGetCurrentIrpStackLocation(Irp)->Parameters.Scsi.Srb;

    if (!Srb)
        return VhdmpCompleteIrp(Irp, STATUS_INVALID_PARAMETER, 0);

    switch (Srb->Function)
    {
        case SRB_FUNCTION_EXECUTE_SCSI:
            return VhdmpQueueSrb(Disk, Irp);

        case SRB_FUNCTION_CLAIM_DEVICE:
            Srb->DataBuffer = Disk->Common.Self;
            Disk->Claimed = TRUE;
            Srb->SrbStatus = SRB_STATUS_SUCCESS;
            return VhdmpCompleteIrp(Irp, STATUS_SUCCESS, 0);

        case SRB_FUNCTION_RELEASE_DEVICE:
            Disk->Claimed = FALSE;
            Srb->SrbStatus = SRB_STATUS_SUCCESS;
            return VhdmpCompleteIrp(Irp, STATUS_SUCCESS, 0);

        case SRB_FUNCTION_FLUSH:
        case SRB_FUNCTION_SHUTDOWN:
        case SRB_FUNCTION_LOCK_QUEUE:
        case SRB_FUNCTION_UNLOCK_QUEUE:
        case SRB_FUNCTION_RELEASE_QUEUE:
        case SRB_FUNCTION_FLUSH_QUEUE:
            Srb->SrbStatus = SRB_STATUS_SUCCESS;
            return VhdmpCompleteIrp(Irp, STATUS_SUCCESS, 0);

        default:
            Srb->SrbStatus = SRB_STATUS_INVALID_REQUEST;
            return VhdmpCompleteIrp(Irp, STATUS_INVALID_DEVICE_REQUEST, 0);
    }
}

static
NTSTATUS
VhdmpDiskQueryId(
    _In_ PVHDMP_DISK Disk,
    _In_ PIRP Irp)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    WCHAR Instance[8] = { 0 };
    PVOID Id;

    switch (Stack->Parameters.QueryId.IdType)
    {
        case BusQueryDeviceID:
            if (Disk->IsDisk)
                Id = VhdmpAllocateIdString(VhdmpDiskDeviceId, sizeof(VhdmpDiskDeviceId));
            else
                Id = VhdmpAllocateIdString(VhdmpDeviceId, sizeof(VhdmpDeviceId));
            break;
        case BusQueryHardwareIDs:
            if (Disk->IsDisk)
                Id = VhdmpAllocateIdString(VhdmpDiskHardwareIds, sizeof(VhdmpDiskHardwareIds));
            else
                Id = VhdmpAllocateIdString(VhdmpHardwareIds, sizeof(VhdmpHardwareIds));
            break;
        case BusQueryCompatibleIDs:
            if (Disk->IsDisk)
                Id = VhdmpAllocateIdString(VhdmpDiskCompatibleIds, sizeof(VhdmpDiskCompatibleIds));
            else
                Id = VhdmpAllocateIdString(VhdmpCompatibleIds, sizeof(VhdmpCompatibleIds));
            break;
        case BusQueryInstanceID:
            RtlStringCbPrintfW(Instance, sizeof(Instance), L"%02X%02X%02X", 0, 0, Disk->Lun);
            Id = VhdmpAllocateIdString(Instance, sizeof(Instance));
            break;
        default:
            return VhdmpCompleteIrp(Irp, Irp->IoStatus.Status, Irp->IoStatus.Information);
    }
    if (!Id)
        return VhdmpCompleteIrp(Irp, STATUS_INSUFFICIENT_RESOURCES, 0);
    return VhdmpCompleteIrp(Irp, STATUS_SUCCESS, (ULONG_PTR)Id);
}

static
NTSTATUS
VhdmpDiskPnp(
    _In_ PVHDMP_DISK Disk,
    _In_ PIRP Irp)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    PDEVICE_CAPABILITIES Capabilities;
    PDEVICE_RELATIONS Relations;
    WCHAR Location[48];
    BOOLEAN Present;
    PVOID Text;

    PAGED_CODE();

    switch (Stack->MinorFunction)
    {
        case IRP_MN_START_DEVICE:
        case IRP_MN_QUERY_STOP_DEVICE:
        case IRP_MN_STOP_DEVICE:
        case IRP_MN_CANCEL_STOP_DEVICE:
        case IRP_MN_QUERY_REMOVE_DEVICE:
        case IRP_MN_CANCEL_REMOVE_DEVICE:
            return VhdmpCompleteIrp(Irp, STATUS_SUCCESS, 0);

        case IRP_MN_SURPRISE_REMOVAL:
            ExAcquireFastMutex(&Disk->Hba->Lock);
            Present = Disk->Present;
            ExReleaseFastMutex(&Disk->Hba->Lock);
            if (!Present)
                VhdmpReleaseBacking(Disk);
            return VhdmpCompleteIrp(Irp, STATUS_SUCCESS, 0);

        case IRP_MN_REMOVE_DEVICE:
            ExAcquireFastMutex(&Disk->Hba->Lock);
            Present = Disk->Present;
            ExReleaseFastMutex(&Disk->Hba->Lock);
            VhdmpCompleteIrp(Irp, STATUS_SUCCESS, 0);
            if (!Present)
            {
                VhdmpReleaseBacking(Disk);
                VhdmpDeleteDisk(Disk);
            }
            return STATUS_SUCCESS;

        case IRP_MN_QUERY_ID:
            return VhdmpDiskQueryId(Disk, Irp);

        case IRP_MN_QUERY_DEVICE_TEXT:
            if (Stack->Parameters.QueryDeviceText.DeviceTextType == DeviceTextDescription)
            {
                if (Disk->IsDisk)
                    Text = VhdmpAllocateIdString(VhdmpDiskDescription, sizeof(VhdmpDiskDescription));
                else
                    Text = VhdmpAllocateIdString(VhdmpDescription, sizeof(VhdmpDescription));
            }
            else if (Stack->Parameters.QueryDeviceText.DeviceTextType == DeviceTextLocationInformation)
            {
                RtlStringCbPrintfW(Location, sizeof(Location), L"Bus Number 0, Target Id 0, LUN %lu", Disk->Lun);
                Text = VhdmpAllocateIdString(Location, (wcslen(Location) + 1) * sizeof(WCHAR));
            }
            else
            {
                return VhdmpCompleteIrp(Irp, Irp->IoStatus.Status, Irp->IoStatus.Information);
            }
            if (!Text)
                return VhdmpCompleteIrp(Irp, STATUS_INSUFFICIENT_RESOURCES, 0);
            return VhdmpCompleteIrp(Irp, STATUS_SUCCESS, (ULONG_PTR)Text);

        case IRP_MN_QUERY_CAPABILITIES:
            Capabilities = Stack->Parameters.DeviceCapabilities.Capabilities;
            if (Capabilities->Version != 1 || Capabilities->Size < sizeof(DEVICE_CAPABILITIES))
                return VhdmpCompleteIrp(Irp, STATUS_UNSUCCESSFUL, 0);
            Capabilities->LockSupported = FALSE;
            Capabilities->EjectSupported = TRUE;
            Capabilities->Removable = FALSE;
            Capabilities->DockDevice = FALSE;
            Capabilities->UniqueID = FALSE;
            Capabilities->SilentInstall = TRUE;
            Capabilities->RawDeviceOK = TRUE;
            Capabilities->SurpriseRemovalOK = FALSE;
            Capabilities->Address = 0;
            Capabilities->UINumber = 1;
            Capabilities->DeviceState[PowerSystemWorking] = PowerDeviceD0;
            Capabilities->DeviceState[PowerSystemSleeping1] = PowerDeviceD3;
            Capabilities->DeviceState[PowerSystemSleeping2] = PowerDeviceD3;
            Capabilities->DeviceState[PowerSystemSleeping3] = PowerDeviceD3;
            Capabilities->DeviceState[PowerSystemHibernate] = PowerDeviceD3;
            Capabilities->DeviceState[PowerSystemShutdown] = PowerDeviceD3;
            return VhdmpCompleteIrp(Irp, STATUS_SUCCESS, 0);

        case IRP_MN_QUERY_DEVICE_RELATIONS:
            if (Stack->Parameters.QueryDeviceRelations.Type != TargetDeviceRelation)
                return VhdmpCompleteIrp(Irp, Irp->IoStatus.Status, Irp->IoStatus.Information);
            Relations = ExAllocatePoolWithTag(PagedPool, sizeof(DEVICE_RELATIONS), TAG_VHDMP);
            if (!Relations)
                return VhdmpCompleteIrp(Irp, STATUS_INSUFFICIENT_RESOURCES, 0);
            Relations->Count = 1;
            Relations->Objects[0] = Disk->Common.Self;
            ObReferenceObject(Disk->Common.Self);
            return VhdmpCompleteIrp(Irp, STATUS_SUCCESS, (ULONG_PTR)Relations);

        case IRP_MN_QUERY_RESOURCES:
        case IRP_MN_QUERY_RESOURCE_REQUIREMENTS:
            return VhdmpCompleteIrp(Irp, STATUS_SUCCESS, 0);

        default:
            return VhdmpCompleteIrp(Irp, Irp->IoStatus.Status, Irp->IoStatus.Information);
    }
}

static
VOID
VhdmpHbaRemoveDisks(
    _In_ PVHDMP_HBA Hba)
{
    PLIST_ENTRY Link;
    PVHDMP_DISK Disk;

    PAGED_CODE();

    for (;;)
    {
        ExAcquireFastMutex(&Hba->Lock);
        if (IsListEmpty(&Hba->Disks))
        {
            ExReleaseFastMutex(&Hba->Lock);
            break;
        }
        Link = RemoveHeadList(&Hba->Disks);
        Disk = CONTAINING_RECORD(Link, VHDMP_DISK, Link);
        Disk->Present = FALSE;
        Disk->Owner = NULL;
        ExReleaseFastMutex(&Hba->Lock);
        VhdmpReleaseBacking(Disk);
        VhdmpDeleteDisk(Disk);
    }
}

static
NTSTATUS
NTAPI
VhdmpInterfaceChange(
    _In_ PVOID NotificationStructure,
    _Inout_opt_ PVOID Context)
{
    PVHDMP_HBA Hba = Context;

    UNREFERENCED_PARAMETER(NotificationStructure);
    KeSetEvent(&Hba->InterfaceArrival, IO_NO_INCREMENT, FALSE);
    return STATUS_SUCCESS;
}

typedef struct _VHDMP_VOLUME_WORK
{
    PIO_WORKITEM Item;
    PVHDMP_HBA Hba;
    UNICODE_STRING Link;
} VHDMP_VOLUME_WORK, *PVHDMP_VOLUME_WORK;

static
NTSTATUS
VhdmpVolumeDiskNumber(
    _In_ PDEVICE_OBJECT Device,
    _In_ PFILE_OBJECT FileObject,
    _Out_ PBOOLEAN IsCdRom,
    _Out_ PULONG DiskNumber)
{
    STORAGE_DEVICE_NUMBER Number;
    VOLUME_DISK_EXTENTS Extents;
    IO_STATUS_BLOCK Iosb;
    KEVENT Event;
    NTSTATUS Status;
    PIRP Irp;

    PAGED_CODE();

    KeInitializeEvent(&Event, NotificationEvent, FALSE);
    RtlZeroMemory(&Extents, sizeof(Extents));
    Irp = IoBuildDeviceIoControlRequest(IOCTL_VOLUME_GET_VOLUME_DISK_EXTENTS, Device, NULL, 0, &Extents, sizeof(Extents),
                                        FALSE, &Event, &Iosb);
    if (!Irp)
        return STATUS_INSUFFICIENT_RESOURCES;
    IoGetNextIrpStackLocation(Irp)->FileObject = FileObject;
    Status = IoCallDriver(Device, Irp);
    if (Status == STATUS_PENDING)
    {
        KeWaitForSingleObject(&Event, Executive, KernelMode, FALSE, NULL);
        Status = Iosb.Status;
    }
    if ((NT_SUCCESS(Status) || Status == STATUS_BUFFER_OVERFLOW) && Extents.NumberOfDiskExtents)
    {
        *IsCdRom = FALSE;
        *DiskNumber = Extents.Extents[0].DiskNumber;
        return STATUS_SUCCESS;
    }

    KeInitializeEvent(&Event, NotificationEvent, FALSE);
    RtlZeroMemory(&Number, sizeof(Number));
    Irp = IoBuildDeviceIoControlRequest(IOCTL_STORAGE_GET_DEVICE_NUMBER, Device, NULL, 0, &Number, sizeof(Number),
                                        FALSE, &Event, &Iosb);
    if (!Irp)
        return STATUS_INSUFFICIENT_RESOURCES;
    IoGetNextIrpStackLocation(Irp)->FileObject = FileObject;
    Status = IoCallDriver(Device, Irp);
    if (Status == STATUS_PENDING)
    {
        KeWaitForSingleObject(&Event, Executive, KernelMode, FALSE, NULL);
        Status = Iosb.Status;
    }
    if (!NT_SUCCESS(Status) || Number.DeviceType != FILE_DEVICE_CD_ROM)
        return NT_SUCCESS(Status) ? STATUS_NOT_FOUND : Status;
    *IsCdRom = TRUE;
    *DiskNumber = Number.DeviceNumber;
    return STATUS_SUCCESS;
}

static
NTSTATUS
VhdmpMountMgrControl(
    _In_ PDEVICE_OBJECT MountMgr,
    _In_ PFILE_OBJECT FileObject,
    _In_ ULONG Code,
    _In_reads_bytes_(InLength) PVOID In,
    _In_ ULONG InLength,
    _Out_writes_bytes_opt_(OutLength) PVOID Out,
    _In_ ULONG OutLength)
{
    IO_STATUS_BLOCK Iosb;
    KEVENT Event;
    NTSTATUS Status;
    PIRP Irp;

    PAGED_CODE();

    KeInitializeEvent(&Event, NotificationEvent, FALSE);
    Irp = IoBuildDeviceIoControlRequest(Code, MountMgr, In, InLength, Out, OutLength, FALSE, &Event, &Iosb);
    if (!Irp)
        return STATUS_INSUFFICIENT_RESOURCES;
    IoGetNextIrpStackLocation(Irp)->FileObject = FileObject;
    Status = IoCallDriver(MountMgr, Irp);
    if (Status == STATUS_PENDING)
    {
        KeWaitForSingleObject(&Event, Executive, KernelMode, FALSE, NULL);
        Status = Iosb.Status;
    }
    return Status;
}

static
VOID
VhdmpForgetNoDriveLetter(
    _In_reads_bytes_(UniqueIdLength) const UCHAR *UniqueId,
    _In_ USHORT UniqueIdLength)
{
    UNICODE_STRING KeyName = RTL_CONSTANT_STRING(L"\\Registry\\Machine\\System\\MountedDevices"), ValueName;
    PKEY_VALUE_FULL_INFORMATION Value;
    OBJECT_ATTRIBUTES Attributes;
    ULONG Index = 0, Length;
    HANDLE Key;
    NTSTATUS Status;

    PAGED_CODE();

    InitializeObjectAttributes(&Attributes, &KeyName, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
    if (!NT_SUCCESS(ZwOpenKey(&Key, KEY_QUERY_VALUE | KEY_SET_VALUE, &Attributes)))
        return;
    Value = ExAllocatePoolWithTag(PagedPool, PAGE_SIZE, TAG_VHDMP);
    while (Value)
    {
        Status = ZwEnumerateValueKey(Key, Index, KeyValueFullInformation, Value, PAGE_SIZE, &Length);
        if (Status == STATUS_NO_MORE_ENTRIES)
            break;
        Index++;
        if (!NT_SUCCESS(Status) || Value->NameLength < sizeof(WCHAR) || Value->Name[0] != L'#' ||
            Value->Type != REG_BINARY || Value->DataLength != UniqueIdLength ||
            RtlCompareMemory((PUCHAR)Value + Value->DataOffset, UniqueId, UniqueIdLength) != UniqueIdLength)
        {
            continue;
        }
        ValueName.Buffer = Value->Name;
        ValueName.Length = ValueName.MaximumLength = (USHORT)Value->NameLength;
        if (NT_SUCCESS(ZwDeleteValueKey(Key, &ValueName)))
            Index--;
    }
    if (Value)
        ExFreePoolWithTag(Value, TAG_VHDMP);
    ZwClose(Key);
}

static
VOID
VhdmpRemoveDriveLetters(
    _In_ PDEVICE_OBJECT Volume)
{
    UNICODE_STRING MountMgrName = RTL_CONSTANT_STRING(MOUNTMGR_DEVICE_NAME), Link;
    PMOUNTMGR_MOUNT_POINT Query, Delete;
    PMOUNTMGR_MOUNT_POINTS Points;
    POBJECT_NAME_INFORMATION Name;
    PFILE_OBJECT FileObject;
    PDEVICE_OBJECT MountMgr;
    LARGE_INTEGER Delay;
    ULONG Length = 0, Try, Index, Deleted = 0;
    PUCHAR UniqueId = NULL;
    USHORT UniqueIdLength = 0;
    NTSTATUS Status;

    PAGED_CODE();

    Status = ObQueryNameString(Volume, NULL, 0, &Length);
    if (Status != STATUS_INFO_LENGTH_MISMATCH || !Length)
        return;
    Name = ExAllocatePoolWithTag(PagedPool, Length, TAG_VHDMP);
    Query = ExAllocatePoolZero(PagedPool, sizeof(*Query) + Length, TAG_VHDMP);
    Points = ExAllocatePoolWithTag(PagedPool, PAGE_SIZE, TAG_VHDMP);
    Delete = ExAllocatePoolZero(PagedPool, sizeof(*Delete) + 64, TAG_VHDMP);
    if (!Name || !Query || !Points || !Delete || !NT_SUCCESS(ObQueryNameString(Volume, Name, Length, &Length)) ||
        !NT_SUCCESS(IoGetDeviceObjectPointer(&MountMgrName, FILE_READ_ATTRIBUTES, &FileObject, &MountMgr)))
    {
        goto Done;
    }
    Query->DeviceNameOffset = sizeof(*Query);
    Query->DeviceNameLength = Name->Name.Length;
    RtlCopyMemory(Query + 1, Name->Name.Buffer, Name->Name.Length);
    Delay.QuadPart = -10000LL * 100;
    for (Try = 0; Try < 20 && !Deleted; Try++)
    {
        RtlZeroMemory(Points, PAGE_SIZE);
        Status = VhdmpMountMgrControl(MountMgr, FileObject, IOCTL_MOUNTMGR_QUERY_POINTS, Query,
                                      sizeof(*Query) + Name->Name.Length, Points, PAGE_SIZE);
        for (Index = 0; NT_SUCCESS(Status) && Index < Points->NumberOfMountPoints; Index++)
        {
            PMOUNTMGR_MOUNT_POINT Point = &Points->MountPoints[Index];

            if (Point->SymbolicLinkNameOffset + Point->SymbolicLinkNameLength > PAGE_SIZE || Point->SymbolicLinkNameLength > 64)
                continue;
            Link.Buffer = (PWSTR)((PUCHAR)Points + Point->SymbolicLinkNameOffset);
            Link.Length = Link.MaximumLength = Point->SymbolicLinkNameLength;
            if (!MOUNTMGR_IS_DRIVE_LETTER(&Link))
                continue;
            if (!UniqueId && Point->UniqueIdLength && (ULONG)Point->UniqueIdOffset + Point->UniqueIdLength <= PAGE_SIZE)
            {
                UniqueId = ExAllocatePoolWithTag(PagedPool, Point->UniqueIdLength, TAG_VHDMP);
                if (UniqueId)
                {
                    UniqueIdLength = Point->UniqueIdLength;
                    RtlCopyMemory(UniqueId, (PUCHAR)Points + Point->UniqueIdOffset, UniqueIdLength);
                }
            }
            RtlZeroMemory(Delete, sizeof(*Delete) + 64);
            Delete->SymbolicLinkNameOffset = sizeof(*Delete);
            Delete->SymbolicLinkNameLength = Link.Length;
            RtlCopyMemory(Delete + 1, Link.Buffer, Link.Length);
            if (NT_SUCCESS(VhdmpMountMgrControl(MountMgr, FileObject, IOCTL_MOUNTMGR_DELETE_POINTS, Delete,
                                                sizeof(*Delete) + Link.Length, Points, PAGE_SIZE)))
            {
                Deleted++;
            }
            break;
        }
        if (!Deleted)
            KeDelayExecutionThread(KernelMode, FALSE, &Delay);
    }
    ObDereferenceObject(FileObject);
    if (Deleted && UniqueId)
        VhdmpForgetNoDriveLetter(UniqueId, UniqueIdLength);

Done:
    if (UniqueId)
        ExFreePoolWithTag(UniqueId, TAG_VHDMP);
    if (Delete)
        ExFreePoolWithTag(Delete, TAG_VHDMP);
    if (Points)
        ExFreePoolWithTag(Points, TAG_VHDMP);
    if (Query)
        ExFreePoolWithTag(Query, TAG_VHDMP);
    if (Name)
        ExFreePoolWithTag(Name, TAG_VHDMP);
}

static
VOID
NTAPI
VhdmpVolumeWorker(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_opt_ PVOID Context)
{
    PVHDMP_VOLUME_WORK Work = Context;
    PVHDMP_HBA Hba;
    PSECURITY_DESCRIPTOR Sd = NULL;
    PFILE_OBJECT FileObject;
    PDEVICE_OBJECT Device;
    PLIST_ENTRY Link;
    PVHDMP_DISK Disk;
    BOOLEAN NoLetter = FALSE, IsCdRom, Found, Pending;
    ULONG DiskNumber, Length, Try;
    LARGE_INTEGER Delay;
    HANDLE Handle;
    NTSTATUS Status;

    UNREFERENCED_PARAMETER(DeviceObject);
    PAGED_CODE();
    ASSERT(Work);
    Hba = Work->Hba;

    Status = IoGetDeviceObjectPointer(&Work->Link, FILE_READ_ATTRIBUTES, &FileObject, &Device);
    if (NT_SUCCESS(Status))
    {
        if (NT_SUCCESS(VhdmpVolumeDiskNumber(Device, FileObject, &IsCdRom, &DiskNumber)))
        {
            Delay.QuadPart = -10000LL * 100;
            for (Try = 0; Try < 30; Try++)
            {
                Found = Pending = FALSE;
                ExAcquireFastMutex(&Hba->Lock);
                for (Link = Hba->Disks.Flink; Link != &Hba->Disks; Link = Link->Flink)
                {
                    Disk = CONTAINING_RECORD(Link, VHDMP_DISK, Link);
                    if (!Disk->Present || Disk->NonPnp || Disk->IsDisk == IsCdRom)
                        continue;
                    if (Disk->DeviceNumber == MAXULONG)
                        Pending = TRUE;
                    if (Disk->DeviceNumber != DiskNumber)
                        continue;
                    Found = TRUE;
                    NoLetter = (Disk->Flags & VHDMP_ATTACH_NO_DRIVE_LETTER) != 0;
                    if (Disk->VolumeSd && Disk->IsDisk)
                    {
                        Length = RtlLengthSecurityDescriptor(Disk->VolumeSd);
                        Sd = ExAllocatePoolWithTag(PagedPool, Length, TAG_VHDMP);
                        if (Sd)
                            RtlCopyMemory(Sd, Disk->VolumeSd, Length);
                    }
                    break;
                }
                ExReleaseFastMutex(&Hba->Lock);
                if (Found || !Pending)
                    break;
                KeDelayExecutionThread(KernelMode, FALSE, &Delay);
            }
        }
        if (Sd)
        {
            OBJECT_ATTRIBUTES Attributes;
            IO_STATUS_BLOCK Iosb;

            InitializeObjectAttributes(&Attributes, &Work->Link, OBJ_KERNEL_HANDLE | OBJ_CASE_INSENSITIVE, NULL, NULL);
            Status = ZwOpenFile(&Handle, WRITE_DAC | WRITE_OWNER | SYNCHRONIZE, &Attributes, &Iosb,
                                FILE_SHARE_READ | FILE_SHARE_WRITE, 0);
            if (NT_SUCCESS(Status))
            {
                Status = ZwSetSecurityObject(Handle, OWNER_SECURITY_INFORMATION | GROUP_SECURITY_INFORMATION |
                                                     DACL_SECURITY_INFORMATION, Sd);
                ZwClose(Handle);
            }
            if (!NT_SUCCESS(Status))
                DPRINT1("vhdmp: cannot secure %wZ: 0x%08lx\n", &Work->Link, Status);
            ExFreePoolWithTag(Sd, TAG_VHDMP);
        }
        if (NoLetter)
            VhdmpRemoveDriveLetters(FileObject->DeviceObject);
        ObDereferenceObject(FileObject);
    }
    IoFreeWorkItem(Work->Item);
    VhdmpFreeString(&Work->Link);
    ExFreePoolWithTag(Work, TAG_VHDMP);
}

static
NTSTATUS
NTAPI
VhdmpVolumeChange(
    _In_ PVOID NotificationStructure,
    _Inout_opt_ PVOID Context)
{
    PDEVICE_INTERFACE_CHANGE_NOTIFICATION Change = NotificationStructure;
    PVHDMP_HBA Hba = Context;
    PVHDMP_VOLUME_WORK Work;

    PAGED_CODE();
    ASSERT(Hba);

    if (!IsEqualGUID(&Change->Event, &VhdmpInterfaceArrival))
        return STATUS_SUCCESS;
    Work = ExAllocatePoolZero(NonPagedPool, sizeof(*Work), TAG_VHDMP);
    if (!Work)
        return STATUS_SUCCESS;
    Work->Hba = Hba;
    Work->Item = IoAllocateWorkItem(Hba->Common.Self);
    if (!Work->Item || !NT_SUCCESS(VhdmpCopyString(&Work->Link, Change->SymbolicLinkName)))
    {
        if (Work->Item)
            IoFreeWorkItem(Work->Item);
        ExFreePoolWithTag(Work, TAG_VHDMP);
        return STATUS_SUCCESS;
    }
    IoQueueWorkItem(Work->Item, VhdmpVolumeWorker, DelayedWorkQueue, Work);
    return STATUS_SUCCESS;
}

static
NTSTATUS
VhdmpHbaPnp(
    _In_ PVHDMP_HBA Hba,
    _In_ PIRP Irp)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    PDEVICE_RELATIONS Relations, Old;
    PLIST_ENTRY Link;
    PVHDMP_DISK Disk;
    ULONG Count, OldCount, Index;
    NTSTATUS Status;

    PAGED_CODE();

    switch (Stack->MinorFunction)
    {
        case IRP_MN_START_DEVICE:
            Status = IoForwardIrpSynchronously(Hba->LowerDevice, Irp) ? Irp->IoStatus.Status : STATUS_UNSUCCESSFUL;
            if (NT_SUCCESS(Status) && !Hba->Started)
            {
                if (!NT_SUCCESS(IoRegisterPlugPlayNotification(EventCategoryDeviceInterfaceChange,
                                                               0,
                                                               (PVOID)&VhdmpCdRomInterface,
                                                               Hba->Common.Self->DriverObject,
                                                               VhdmpInterfaceChange,
                                                               Hba,
                                                               &Hba->Notification)))
                {
                    Hba->Notification = NULL;
                }
                if (!NT_SUCCESS(IoRegisterPlugPlayNotification(EventCategoryDeviceInterfaceChange,
                                                               0,
                                                               (PVOID)&VhdmpDiskInterface,
                                                               Hba->Common.Self->DriverObject,
                                                               VhdmpInterfaceChange,
                                                               Hba,
                                                               &Hba->DiskNotification)))
                {
                    Hba->DiskNotification = NULL;
                }
                if (!NT_SUCCESS(IoRegisterPlugPlayNotification(EventCategoryDeviceInterfaceChange,
                                                               0,
                                                               (PVOID)&VhdmpVolumeInterface,
                                                               Hba->Common.Self->DriverObject,
                                                               VhdmpVolumeChange,
                                                               Hba,
                                                               &Hba->VolumeNotification)))
                {
                    Hba->VolumeNotification = NULL;
                }
                Hba->Started = TRUE;
            }
            return VhdmpCompleteIrp(Irp, Status, 0);

        case IRP_MN_QUERY_DEVICE_RELATIONS:
            if (Stack->Parameters.QueryDeviceRelations.Type != BusRelations)
                break;
            Old = (PDEVICE_RELATIONS)Irp->IoStatus.Information;
            OldCount = Old ? Old->Count : 0;
            ExAcquireFastMutex(&Hba->Lock);
            Count = 0;
            for (Link = Hba->Disks.Flink; Link != &Hba->Disks; Link = Link->Flink)
                Count += !CONTAINING_RECORD(Link, VHDMP_DISK, Link)->NonPnp;
            Relations = ExAllocatePoolWithTag(PagedPool,
                                              FIELD_OFFSET(DEVICE_RELATIONS, Objects) +
                                              (OldCount + Count + 1) * sizeof(PDEVICE_OBJECT),
                                              TAG_VHDMP);
            if (!Relations)
            {
                ExReleaseFastMutex(&Hba->Lock);
                return VhdmpCompleteIrp(Irp, STATUS_INSUFFICIENT_RESOURCES, 0);
            }
            for (Index = 0; Index < OldCount; Index++)
                Relations->Objects[Index] = Old->Objects[Index];
            for (Link = Hba->Disks.Flink; Link != &Hba->Disks; Link = Link->Flink)
            {
                Disk = CONTAINING_RECORD(Link, VHDMP_DISK, Link);
                ASSERT(Disk->Present);
                if (Disk->NonPnp)
                    continue;
                Disk->Enumerated = TRUE;
                ObReferenceObject(Disk->Common.Self);
                Relations->Objects[Index++] = Disk->Common.Self;
            }
            ExReleaseFastMutex(&Hba->Lock);
            Relations->Count = Index;
            if (Old)
                ExFreePool(Old);
            Irp->IoStatus.Information = (ULONG_PTR)Relations;
            Irp->IoStatus.Status = STATUS_SUCCESS;
            break;

        case IRP_MN_QUERY_STOP_DEVICE:
        case IRP_MN_QUERY_REMOVE_DEVICE:
        case IRP_MN_CANCEL_STOP_DEVICE:
        case IRP_MN_CANCEL_REMOVE_DEVICE:
        case IRP_MN_STOP_DEVICE:
        case IRP_MN_SURPRISE_REMOVAL:
            Irp->IoStatus.Status = STATUS_SUCCESS;
            break;

        case IRP_MN_REMOVE_DEVICE:
            VhdmpHbaRemoveDisks(Hba);
            if (Hba->Notification)
            {
                IoUnregisterPlugPlayNotificationEx(Hba->Notification);
                Hba->Notification = NULL;
            }
            if (Hba->DiskNotification)
            {
                IoUnregisterPlugPlayNotificationEx(Hba->DiskNotification);
                Hba->DiskNotification = NULL;
            }
            if (Hba->VolumeNotification)
            {
                IoUnregisterPlugPlayNotificationEx(Hba->VolumeNotification);
                Hba->VolumeNotification = NULL;
            }
            if (Hba->Control)
            {
                ((PVHDMP_CONTROL)Hba->Control->DeviceExtension)->Hba = NULL;
                IoDeleteDevice(Hba->Control);
                Hba->Control = NULL;
            }
            if (Hba->PortLink.Buffer)
            {
                IoDeleteSymbolicLink(&Hba->PortLink);
                ExFreePoolWithTag(Hba->PortLink.Buffer, TAG_VHDMP);
                RtlInitEmptyUnicodeString(&Hba->PortLink, NULL, 0);
            }
            Irp->IoStatus.Status = STATUS_SUCCESS;
            IoSkipCurrentIrpStackLocation(Irp);
            Status = IoCallDriver(Hba->LowerDevice, Irp);
            IoDetachDevice(Hba->LowerDevice);
            IoDeleteDevice(Hba->Common.Self);
            return Status;
    }

    IoSkipCurrentIrpStackLocation(Irp);
    return IoCallDriver(Hba->LowerDevice, Irp);
}

static
NTSTATUS
NTAPI
VhdmpDispatch(
    _In_ PDEVICE_OBJECT DeviceObject,
    _Inout_ PIRP Irp)
{
    PVHDMP_COMMON Common = DeviceObject->DeviceExtension;
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    PVHDMP_HBA Hba;
    PVHDMP_DISK Disk;

    switch (Common->Type)
    {
        case VhdmpControlExtension:
            return VhdmpControlDispatch((PVHDMP_CONTROL)Common, Irp);

        case VhdmpHbaExtension:
            Hba = (PVHDMP_HBA)Common;
            switch (Stack->MajorFunction)
            {
                case IRP_MJ_PNP:
                    return VhdmpHbaPnp(Hba, Irp);
                case IRP_MJ_POWER:
                    PoStartNextPowerIrp(Irp);
                    IoSkipCurrentIrpStackLocation(Irp);
                    return PoCallDriver(Hba->LowerDevice, Irp);
                case IRP_MJ_SYSTEM_CONTROL:
                    IoSkipCurrentIrpStackLocation(Irp);
                    return IoCallDriver(Hba->LowerDevice, Irp);
                case IRP_MJ_CREATE:
                case IRP_MJ_CLOSE:
                case IRP_MJ_CLEANUP:
                    return VhdmpCompleteIrp(Irp, STATUS_SUCCESS, 0);
                case IRP_MJ_DEVICE_CONTROL:
                    return VhdmpHbaDeviceControl(Hba, Irp);
                default:
                    return VhdmpCompleteIrp(Irp, STATUS_INVALID_DEVICE_REQUEST, 0);
            }

        case VhdmpDiskExtension:
            Disk = (PVHDMP_DISK)Common;
            if (Disk->NonPnp)
            {
                switch (Stack->MajorFunction)
                {
                    case IRP_MJ_READ:
                    case IRP_MJ_WRITE:
                    case IRP_MJ_FLUSH_BUFFERS:
                        return VhdmpQueueSrb(Disk, Irp);
                    case IRP_MJ_DEVICE_CONTROL:
                        return VhdmpNonPnpDeviceControl(Disk, Irp);
                    case IRP_MJ_CREATE:
                    case IRP_MJ_CLOSE:
                    case IRP_MJ_CLEANUP:
                        return VhdmpCompleteIrp(Irp, STATUS_SUCCESS, 0);
                    default:
                        return VhdmpCompleteIrp(Irp, STATUS_INVALID_DEVICE_REQUEST, 0);
                }
            }
            switch (Stack->MajorFunction)
            {
                case IRP_MJ_SCSI:
                    return VhdmpDiskScsi(Disk, Irp);
                case IRP_MJ_DEVICE_CONTROL:
                    return VhdmpDiskDeviceControl(Disk, Irp);
                case IRP_MJ_PNP:
                    return VhdmpDiskPnp(Disk, Irp);
                case IRP_MJ_POWER:
                    PoStartNextPowerIrp(Irp);
                    if (Stack->MinorFunction == IRP_MN_SET_POWER || Stack->MinorFunction == IRP_MN_QUERY_POWER)
                        return VhdmpCompleteIrp(Irp, STATUS_SUCCESS, 0);
                    return VhdmpCompleteIrp(Irp, Irp->IoStatus.Status, Irp->IoStatus.Information);
                case IRP_MJ_SYSTEM_CONTROL:
                    return VhdmpCompleteIrp(Irp, Irp->IoStatus.Status, Irp->IoStatus.Information);
                case IRP_MJ_CREATE:
                    return VhdmpCompleteIrp(Irp, VhdmpCheckCreate(Disk, Irp), 0);
                case IRP_MJ_CLOSE:
                case IRP_MJ_CLEANUP:
                    return VhdmpCompleteIrp(Irp, STATUS_SUCCESS, 0);
                default:
                    return VhdmpCompleteIrp(Irp, STATUS_INVALID_DEVICE_REQUEST, 0);
            }
    }

    ASSERT(FALSE);
    return VhdmpCompleteIrp(Irp, STATUS_INVALID_DEVICE_REQUEST, 0);
}

static
NTSTATUS
NTAPI
VhdmpAddDevice(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_ PDEVICE_OBJECT PhysicalDeviceObject)
{
    static const UNICODE_STRING Sddl = RTL_CONSTANT_STRING(L"D:P(A;;GA;;;SY)(A;;GA;;;BA)(A;;GRGW;;;WD)(A;;GR;;;RC)");
    UNICODE_STRING ControlName = RTL_CONSTANT_STRING(VHDMP_CONTROL_DEVICE_NAME);
    PDEVICE_OBJECT Fdo, Control;
    PVHDMP_CONTROL ControlExtension;
    UNICODE_STRING PortName;
    WCHAR PortBuffer[32], LinkBuffer[32];
    PVHDMP_HBA Hba;
    NTSTATUS Status;
    ULONG Port;

    PAGED_CODE();

    for (Port = IoGetConfigurationInformation()->ScsiPortCount; ; Port++)
    {
        RtlStringCbPrintfW(PortBuffer, sizeof(PortBuffer), L"\\Device\\ScsiPort%lu", Port);
        RtlInitUnicodeString(&PortName, PortBuffer);
        Status = IoCreateDevice(DriverObject, sizeof(VHDMP_HBA), &PortName, FILE_DEVICE_CONTROLLER,
                                FILE_DEVICE_SECURE_OPEN, FALSE, &Fdo);
        if (Status != STATUS_OBJECT_NAME_COLLISION || Port >= VHDMP_MAX_PORT_PROBE)
            break;
    }
    if (!NT_SUCCESS(Status))
        return Status;
    InterlockedIncrement((PLONG)&IoGetConfigurationInformation()->ScsiPortCount);

    Hba = Fdo->DeviceExtension;
    RtlZeroMemory(Hba, sizeof(*Hba));
    Hba->Common.Type = VhdmpHbaExtension;
    Hba->Common.Self = Fdo;
    Hba->PortNumber = Port;
    RtlStringCbPrintfW(LinkBuffer, sizeof(LinkBuffer), L"\\DosDevices\\Scsi%lu:", Port);
    Hba->PortLink.Length = 0;
    Hba->PortLink.MaximumLength = sizeof(LinkBuffer);
    Hba->PortLink.Buffer = ExAllocatePoolWithTag(PagedPool, sizeof(LinkBuffer), TAG_VHDMP);
    if (Hba->PortLink.Buffer)
    {
        RtlAppendUnicodeToString(&Hba->PortLink, LinkBuffer);
        if (!NT_SUCCESS(IoCreateSymbolicLink(&Hba->PortLink, &PortName)))
        {
            ExFreePoolWithTag(Hba->PortLink.Buffer, TAG_VHDMP);
            RtlInitEmptyUnicodeString(&Hba->PortLink, NULL, 0);
        }
    }
    Hba->Pdo = PhysicalDeviceObject;
    ExInitializeFastMutex(&Hba->Lock);
    InitializeListHead(&Hba->Disks);
    KeInitializeEvent(&Hba->InterfaceArrival, SynchronizationEvent, FALSE);

    Status = IoCreateDeviceSecure(DriverObject, sizeof(VHDMP_CONTROL), &ControlName, FILE_DEVICE_UNKNOWN,
                                  FILE_DEVICE_SECURE_OPEN, FALSE, &Sddl, NULL, &Control);
    if (NT_SUCCESS(Status))
    {
        ControlExtension = Control->DeviceExtension;
        ControlExtension->Common.Type = VhdmpControlExtension;
        ControlExtension->Common.Self = Control;
        ControlExtension->Hba = Hba;
        Control->Flags |= DO_BUFFERED_IO;
        Control->Flags &= ~DO_DEVICE_INITIALIZING;
        Hba->Control = Control;
    }
    else
    {
        DPRINT1("vhdmp: no control device: 0x%08lx\n", Status);
    }

    Hba->LowerDevice = IoAttachDeviceToDeviceStack(Fdo, PhysicalDeviceObject);
    if (!Hba->LowerDevice)
    {
        if (Hba->Control)
            IoDeleteDevice(Hba->Control);
        IoDeleteDevice(Fdo);
        return STATUS_NO_SUCH_DEVICE;
    }
    Fdo->Flags |= DO_POWER_PAGABLE;
    Fdo->Flags &= ~DO_DEVICE_INITIALIZING;
    return STATUS_SUCCESS;
}

static
VOID
NTAPI
VhdmpUnload(
    _In_ PDRIVER_OBJECT DriverObject)
{
    UNREFERENCED_PARAMETER(DriverObject);
}

NTSTATUS
NTAPI
DriverEntry(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_ PUNICODE_STRING RegistryPath)
{
    ULONG Index;

    UNREFERENCED_PARAMETER(RegistryPath);

    for (Index = 0; Index <= IRP_MJ_MAXIMUM_FUNCTION; Index++)
        DriverObject->MajorFunction[Index] = VhdmpDispatch;
    DriverObject->DriverExtension->AddDevice = VhdmpAddDevice;
    DriverObject->DriverUnload = VhdmpUnload;
    return STATUS_SUCCESS;
}
