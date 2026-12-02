/*
 * PROJECT:     LiberNT Virtual Disk Driver
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Owns virtual disk handles and attaches their images through vdiskmp
 * COPYRIGHT:   Copyright 2026 Siddharth Upadhyay <siddharthu333@gmail.com>
 */

#include <ntifs.h>
#include <ntddscsi.h>
#include <ntstrsafe.h>
#include <wdmsec.h>
#include <initguid.h>
#include <ntddstor.h>
#include <wdmguid.h>
#include <libernt/drivers/vdisk.h>

#define NDEBUG
#include <debug.h>

#define VDISK_TAG 'ksDV'
#define VDISK_MAX_PORTS 64
#define VDISK_ARRIVAL_TIMEOUT_MS 20000

typedef struct _VDISK_HANDLE *PVDISK_HANDLE;

typedef struct _VDISK_ATTACHMENT
{
    LIST_ENTRY Entry;
    PVOID Key;
    HANDLE FileHandle;
    PFILE_OBJECT FileObject;
    ULONG Target;
    ULONG DeviceNumber;
    BOOLEAN Permanent;
    PVDISK_HANDLE Owner;
} VDISK_ATTACHMENT, *PVDISK_ATTACHMENT;

typedef struct _VDISK_HANDLE
{
    HANDLE FileHandle;
    PFILE_OBJECT FileObject;
    PVOID Key;
    ULONGLONG FileSize;
    ULONG Type;
    PVDISK_ATTACHMENT Attachment;
} VDISK_HANDLE;

static ERESOURCE VdiskLock;
static LIST_ENTRY VdiskAttachments;
static PDEVICE_OBJECT VdiskControlDevice;
static PDEVICE_OBJECT VdiskAdapterDevice;
static PFILE_OBJECT VdiskAdapterFile;
static ULONG VdiskAdapterPort;
static KEVENT VdiskArrivalEvent;
static PVOID VdiskNotificationEntry;
static PIRP VdiskEjectIrp;
static PIO_WORKITEM VdiskEjectWorkItem;
static VDISKMP_REQUEST VdiskEjectRequest;

static const UNICODE_STRING VdiskSddl =
    RTL_CONSTANT_STRING(L"D:P(A;;GA;;;SY)(A;;GA;;;BA)(A;;GRGW;;;WD)");

DRIVER_INITIALIZE DriverEntry;
static VOID VdiskArmEjectWait(VOID);

static
VOID
VdiskAcquire(VOID)
{
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    KeEnterCriticalRegion();
    ExAcquireResourceExclusiveLite(&VdiskLock, TRUE);
}

static
VOID
VdiskRelease(VOID)
{
    ExReleaseResourceLite(&VdiskLock);
    KeLeaveCriticalRegion();
}

static
NTSTATUS
VdiskCallService(
    _Inout_ PVDISKMP_REQUEST Request)
{
    IO_STATUS_BLOCK IoStatus;
    KEVENT Event;
    PIRP Irp;
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(ExIsResourceAcquiredExclusiveLite(&VdiskLock));
    ASSERT(VdiskAdapterDevice != NULL);

    Request->Signature = VDISKMP_SIGNATURE;
    KeInitializeEvent(&Event, NotificationEvent, FALSE);
    Irp = IoBuildDeviceIoControlRequest(IOCTL_MINIPORT_PROCESS_SERVICE_IRP,
                                        VdiskAdapterDevice,
                                        Request,
                                        sizeof(*Request),
                                        Request,
                                        sizeof(*Request),
                                        FALSE,
                                        &Event,
                                        &IoStatus);
    if (Irp == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;

    IoGetNextIrpStackLocation(Irp)->FileObject = VdiskAdapterFile;
    Status = IoCallDriver(VdiskAdapterDevice, Irp);
    if (Status == STATUS_PENDING)
    {
        KeWaitForSingleObject(&Event, Executive, KernelMode, FALSE, NULL);
        Status = IoStatus.Status;
    }
    return Status;
}

static
NTSTATUS
VdiskFindAdapter(VOID)
{
    static const UNICODE_STRING DriverName = RTL_CONSTANT_STRING(VDISKMP_DRIVER_NAME);
    VDISKMP_REQUEST Request;
    UNICODE_STRING Name;
    WCHAR Buffer[32];
    PDEVICE_OBJECT Device;
    PFILE_OBJECT File;
    ULONG Port;
    NTSTATUS Status;

    ASSERT(ExIsResourceAcquiredExclusiveLite(&VdiskLock));

    if (VdiskAdapterDevice != NULL)
        return STATUS_SUCCESS;

    for (Port = 0; Port < VDISK_MAX_PORTS; Port++)
    {
        RtlStringCbPrintfW(Buffer, sizeof(Buffer), L"\\Device\\RaidPort%lu", Port);
        RtlInitUnicodeString(&Name, Buffer);
        Status = IoGetDeviceObjectPointer(&Name, FILE_READ_DATA | FILE_WRITE_DATA, &File, &Device);
        if (!NT_SUCCESS(Status))
            continue;

        if (!RtlEqualUnicodeString(&File->DeviceObject->DriverObject->DriverName, &DriverName, TRUE))
        {
            ObDereferenceObject(File);
            continue;
        }

        VdiskAdapterDevice = Device;
        VdiskAdapterFile = File;
        VdiskAdapterPort = Port;
        RtlZeroMemory(&Request, sizeof(Request));
        Request.Function = VDISKMP_FUNCTION_QUERY;
        Status = VdiskCallService(&Request);
        if (NT_SUCCESS(Status))
        {
            VdiskArmEjectWait();
            return STATUS_SUCCESS;
        }

        DPRINT1("vdisk: vdiskmp on port %lu refused the query: 0x%08lx\n", Port, Status);
        VdiskAdapterDevice = NULL;
        VdiskAdapterFile = NULL;
        ObDereferenceObject(File);
    }

    DPRINT1("vdisk: no vdiskmp adapter\n");
    return STATUS_NO_SUCH_DEVICE;
}

static
BOOLEAN
VdiskQueryCdRom(
    _In_ PUNICODE_STRING Link,
    _In_ ULONG Target,
    _Out_ PULONG DeviceNumber)
{
    STORAGE_DEVICE_NUMBER Number;
    IO_STATUS_BLOCK IoStatus;
    SCSI_ADDRESS Address;
    PDEVICE_OBJECT Device;
    PFILE_OBJECT File;
    KEVENT Event;
    PIRP Irp;
    NTSTATUS Status;
    ULONG Index;
    BOOLEAN Found = FALSE;

    if (!NT_SUCCESS(IoGetDeviceObjectPointer(Link, FILE_READ_ATTRIBUTES, &File, &Device)))
        return FALSE;

    for (Index = 0; Index < 2; Index++)
    {
        KeInitializeEvent(&Event, NotificationEvent, FALSE);
        Irp = IoBuildDeviceIoControlRequest(Index == 0 ? IOCTL_SCSI_GET_ADDRESS : IOCTL_STORAGE_GET_DEVICE_NUMBER,
                                            Device,
                                            NULL,
                                            0,
                                            Index == 0 ? (PVOID)&Address : (PVOID)&Number,
                                            Index == 0 ? sizeof(Address) : sizeof(Number),
                                            FALSE,
                                            &Event,
                                            &IoStatus);
        if (Irp == NULL)
            break;
        IoGetNextIrpStackLocation(Irp)->FileObject = File;
        Status = IoCallDriver(Device, Irp);
        if (Status == STATUS_PENDING)
        {
            KeWaitForSingleObject(&Event, Executive, KernelMode, FALSE, NULL);
            Status = IoStatus.Status;
        }
        if (!NT_SUCCESS(Status))
            break;

        if (Index == 0)
        {
            if ((Address.PortNumber != VdiskAdapterPort) || (Address.PathId != 0) ||
                (Address.TargetId != Target) || (Address.Lun != 0))
            {
                break;
            }
        }
        else
        {
            ASSERT(Number.DeviceType == FILE_DEVICE_CD_ROM);
            *DeviceNumber = Number.DeviceNumber;
            Found = TRUE;
        }
    }

    ObDereferenceObject(File);
    return Found;
}

static
NTSTATUS
VdiskWaitForCdRom(
    _In_ ULONG Target,
    _Out_ PULONG DeviceNumber)
{
    LARGE_INTEGER Start, Now, Timeout;
    PWSTR List;
    PWSTR Link;
    UNICODE_STRING Name;
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    KeQuerySystemTime(&Start);
    for (;;)
    {
        KeClearEvent(&VdiskArrivalEvent);
        Status = IoGetDeviceInterfaces(&GUID_DEVINTERFACE_CDROM, NULL, 0, &List);
        if (NT_SUCCESS(Status))
        {
            for (Link = List; *Link != UNICODE_NULL; Link += wcslen(Link) + 1)
            {
                RtlInitUnicodeString(&Name, Link);
                if (VdiskQueryCdRom(&Name, Target, DeviceNumber))
                {
                    ExFreePool(List);
                    return STATUS_SUCCESS;
                }
            }
            ExFreePool(List);
        }

        KeQuerySystemTime(&Now);
        if (Now.QuadPart - Start.QuadPart >= (LONGLONG)VDISK_ARRIVAL_TIMEOUT_MS * 10000)
            return STATUS_IO_TIMEOUT;
        Timeout.QuadPart = -(VDISK_ARRIVAL_TIMEOUT_MS * 10000LL - (Now.QuadPart - Start.QuadPart));
        KeWaitForSingleObject(&VdiskArrivalEvent, Executive, KernelMode, FALSE, &Timeout);
    }
}

static
NTSTATUS
NTAPI
VdiskInterfaceArrival(
    _In_ PVOID NotificationStructure,
    _Inout_opt_ PVOID Context)
{
    PDEVICE_INTERFACE_CHANGE_NOTIFICATION Notification = NotificationStructure;

    UNREFERENCED_PARAMETER(Context);
    if (IsEqualGUID(&Notification->Event, &GUID_DEVICE_INTERFACE_ARRIVAL))
        KeSetEvent(&VdiskArrivalEvent, IO_NO_INCREMENT, FALSE);
    return STATUS_SUCCESS;
}

static
VOID
VdiskDetachLocked(
    _In_ PVDISK_ATTACHMENT Attachment)
{
    VDISKMP_REQUEST Request;
    NTSTATUS Status;

    ASSERT(ExIsResourceAcquiredExclusiveLite(&VdiskLock));

    RtlZeroMemory(&Request, sizeof(Request));
    Request.Function = VDISKMP_FUNCTION_DETACH;
    Request.Target = Attachment->Target;
    Status = VdiskCallService(&Request);
    if (!NT_SUCCESS(Status))
        DPRINT1("vdisk: detaching target %lu gave 0x%08lx\n", Attachment->Target, Status);

    RemoveEntryList(&Attachment->Entry);
    if (Attachment->Owner != NULL)
    {
        ASSERT(Attachment->Owner->Attachment == Attachment);
        Attachment->Owner->Attachment = NULL;
    }
    ObDereferenceObject(Attachment->FileObject);
    ZwClose(Attachment->FileHandle);
    ExFreePoolWithTag(Attachment, VDISK_TAG);
}

static
PVDISK_ATTACHMENT
VdiskFindAttachment(
    _In_ PVDISK_HANDLE Handle)
{
    PLIST_ENTRY Entry;
    PVDISK_ATTACHMENT Attachment;

    ASSERT(ExIsResourceAcquiredExclusiveLite(&VdiskLock));

    if (Handle->Attachment != NULL)
        return Handle->Attachment;
    if (Handle->FileObject == NULL)
        return NULL;

    for (Entry = VdiskAttachments.Flink; Entry != &VdiskAttachments; Entry = Entry->Flink)
    {
        Attachment = CONTAINING_RECORD(Entry, VDISK_ATTACHMENT, Entry);
        if (Attachment->Key == Handle->Key)
            return Attachment;
    }
    return NULL;
}

static
VOID
NTAPI
VdiskEjectWorker(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_opt_ PVOID Context)
{
    PLIST_ENTRY Entry;
    PVDISK_ATTACHMENT Attachment;
    NTSTATUS Status = VdiskEjectIrp->IoStatus.Status;
    ULONG Target = VdiskEjectRequest.Target;

    UNREFERENCED_PARAMETER(DeviceObject);
    UNREFERENCED_PARAMETER(Context);

    VdiskAcquire();
    if (NT_SUCCESS(Status))
    {
        for (Entry = VdiskAttachments.Flink; Entry != &VdiskAttachments; Entry = Entry->Flink)
        {
            Attachment = CONTAINING_RECORD(Entry, VDISK_ATTACHMENT, Entry);
            if (Attachment->Target == Target)
            {
                VdiskDetachLocked(Attachment);
                break;
            }
        }
        VdiskArmEjectWait();
    }
    else
    {
        DPRINT1("vdisk: the eject wait ended with 0x%08lx\n", Status);
        IoFreeIrp(VdiskEjectIrp);
        VdiskEjectIrp = NULL;
    }
    VdiskRelease();
}

static
NTSTATUS
NTAPI
VdiskEjectCompletion(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp,
    _In_opt_ PVOID Context)
{
    UNREFERENCED_PARAMETER(DeviceObject);
    UNREFERENCED_PARAMETER(Context);
    ASSERT(Irp == VdiskEjectIrp);

    IoQueueWorkItem(VdiskEjectWorkItem, VdiskEjectWorker, DelayedWorkQueue, NULL);
    return STATUS_MORE_PROCESSING_REQUIRED;
}

static
VOID
VdiskArmEjectWait(VOID)
{
    PIO_STACK_LOCATION Stack;

    ASSERT(ExIsResourceAcquiredExclusiveLite(&VdiskLock));
    ASSERT(VdiskAdapterDevice != NULL);

    if (VdiskEjectIrp == NULL)
    {
        VdiskEjectIrp = IoAllocateIrp(VdiskAdapterDevice->StackSize, FALSE);
        if (VdiskEjectIrp == NULL)
            return;
    }
    else
    {
        IoReuseIrp(VdiskEjectIrp, STATUS_SUCCESS);
    }

    RtlZeroMemory(&VdiskEjectRequest, sizeof(VdiskEjectRequest));
    VdiskEjectRequest.Signature = VDISKMP_SIGNATURE;
    VdiskEjectRequest.Function = VDISKMP_FUNCTION_WAIT_EJECT;
    VdiskEjectIrp->AssociatedIrp.SystemBuffer = &VdiskEjectRequest;
    Stack = IoGetNextIrpStackLocation(VdiskEjectIrp);
    Stack->MajorFunction = IRP_MJ_DEVICE_CONTROL;
    Stack->FileObject = VdiskAdapterFile;
    Stack->Parameters.DeviceIoControl.IoControlCode = IOCTL_MINIPORT_PROCESS_SERVICE_IRP;
    Stack->Parameters.DeviceIoControl.InputBufferLength = sizeof(VdiskEjectRequest);
    Stack->Parameters.DeviceIoControl.OutputBufferLength = sizeof(VdiskEjectRequest);
    IoSetCompletionRoutine(VdiskEjectIrp, VdiskEjectCompletion, NULL, TRUE, TRUE, TRUE);
    IoCallDriver(VdiskAdapterDevice, VdiskEjectIrp);
}

static
NTSTATUS
VdiskOpen(
    _In_ PVDISK_HANDLE Handle,
    _In_ PIRP Irp,
    _In_ ULONG InputLength)
{
    PVDISK_OPEN Open = Irp->AssociatedIrp.SystemBuffer;
    FILE_STANDARD_INFORMATION Standard;
    OBJECT_ATTRIBUTES ObjectAttributes;
    IO_STATUS_BLOCK IoStatus;
    UNICODE_STRING Path;
    HANDLE File;
    PFILE_OBJECT FileObject;
    NTSTATUS Status;

    if ((InputLength < FIELD_OFFSET(VDISK_OPEN, Path)) ||
        (Open->PathLength == 0) ||
        (Open->PathLength & 1) ||
        (Open->PathLength > InputLength - FIELD_OFFSET(VDISK_OPEN, Path)))
    {
        return STATUS_INVALID_PARAMETER;
    }
    if (Open->Type != VDISK_TYPE_ISO)
        return STATUS_NOT_SUPPORTED;
    if (Handle->FileObject != NULL)
        return STATUS_INVALID_DEVICE_REQUEST;

    Path.Buffer = Open->Path;
    Path.Length = Open->PathLength;
    Path.MaximumLength = Open->PathLength;
    InitializeObjectAttributes(&ObjectAttributes,
                               &Path,
                               OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE |
                               ((Irp->RequestorMode == UserMode) ? OBJ_FORCE_ACCESS_CHECK : 0),
                               NULL,
                               NULL);
    Status = IoCreateFile(&File,
                          GENERIC_READ | SYNCHRONIZE,
                          &ObjectAttributes,
                          &IoStatus,
                          NULL,
                          FILE_ATTRIBUTE_NORMAL,
                          FILE_SHARE_READ,
                          FILE_OPEN,
                          FILE_NON_DIRECTORY_FILE | FILE_SYNCHRONOUS_IO_NONALERT,
                          NULL,
                          0,
                          CreateFileTypeNone,
                          NULL,
                          IO_NO_PARAMETER_CHECKING |
                          ((Irp->RequestorMode == UserMode) ? IO_FORCE_ACCESS_CHECK : 0));
    if (!NT_SUCCESS(Status))
        return Status;

    Status = ZwQueryInformationFile(File, &IoStatus, &Standard, sizeof(Standard), FileStandardInformation);
    if (NT_SUCCESS(Status))
        Status = ObReferenceObjectByHandle(File, 0, *IoFileObjectType, KernelMode, (PVOID *)&FileObject, NULL);
    if (!NT_SUCCESS(Status))
    {
        ZwClose(File);
        return Status;
    }

    Handle->FileHandle = File;
    Handle->FileObject = FileObject;
    Handle->Key = FileObject->FsContext;
    Handle->FileSize = (ULONGLONG)Standard.EndOfFile.QuadPart;
    Handle->Type = Open->Type;
    return STATUS_SUCCESS;
}

static
NTSTATUS
VdiskAttach(
    _In_ PVDISK_HANDLE Handle,
    _In_ PIRP Irp,
    _In_ ULONG InputLength)
{
    PVDISK_ATTACH Attach = Irp->AssociatedIrp.SystemBuffer;
    PVDISK_ATTACHMENT Attachment;
    VDISKMP_REQUEST Request;
    NTSTATUS Status;

    ASSERT(ExIsResourceAcquiredExclusiveLite(&VdiskLock));

    if (InputLength < sizeof(*Attach))
        return STATUS_INVALID_PARAMETER;
    if (Handle->FileObject == NULL)
        return STATUS_INVALID_DEVICE_REQUEST;
    if (Handle->Attachment != NULL)
        return STATUS_SHARING_VIOLATION;

    Status = VdiskFindAdapter();
    if (!NT_SUCCESS(Status))
        return Status;

    Attachment = ExAllocatePoolZero(NonPagedPool, sizeof(*Attachment), VDISK_TAG);
    if (Attachment == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;

    Status = ObOpenObjectByPointer(Handle->FileObject, OBJ_KERNEL_HANDLE, NULL, 0,
                                   *IoFileObjectType, KernelMode, &Attachment->FileHandle);
    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(Attachment, VDISK_TAG);
        return Status;
    }
    ObReferenceObject(Handle->FileObject);
    Attachment->FileObject = Handle->FileObject;
    Attachment->Key = Handle->Key;
    Attachment->Permanent = (Attach->Flags & VDISK_ATTACH_PERMANENT) != 0;

    RtlZeroMemory(&Request, sizeof(Request));
    Request.Function = VDISKMP_FUNCTION_ATTACH;
    Request.FileObject = Attachment->FileObject;
    Request.Size = Handle->FileSize;
    Status = VdiskCallService(&Request);
    if (NT_SUCCESS(Status))
    {
        Attachment->Target = Request.Target;
        Status = VdiskWaitForCdRom(Request.Target, &Attachment->DeviceNumber);
        if (!NT_SUCCESS(Status))
        {
            DPRINT1("vdisk: no CD-ROM device appeared for target %lu: 0x%08lx\n", Request.Target, Status);
            Request.Function = VDISKMP_FUNCTION_DETACH;
            VdiskCallService(&Request);
        }
    }
    if (!NT_SUCCESS(Status))
    {
        ObDereferenceObject(Attachment->FileObject);
        ZwClose(Attachment->FileHandle);
        ExFreePoolWithTag(Attachment, VDISK_TAG);
        return Status;
    }

    Attachment->Owner = Handle;
    Handle->Attachment = Attachment;
    InsertTailList(&VdiskAttachments, &Attachment->Entry);
    return STATUS_SUCCESS;
}

static
NTSTATUS
NTAPI
VdiskCreate(
    _In_ PDEVICE_OBJECT DeviceObject,
    _Inout_ PIRP Irp)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    PVDISK_HANDLE Handle;
    NTSTATUS Status = STATUS_SUCCESS;

    UNREFERENCED_PARAMETER(DeviceObject);

    Handle = ExAllocatePoolZero(PagedPool, sizeof(*Handle), VDISK_TAG);
    if (Handle == NULL)
        Status = STATUS_INSUFFICIENT_RESOURCES;
    else
        Stack->FileObject->FsContext = Handle;

    Irp->IoStatus.Status = Status;
    Irp->IoStatus.Information = NT_SUCCESS(Status) ? FILE_OPENED : 0;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return Status;
}

static
NTSTATUS
NTAPI
VdiskCleanup(
    _In_ PDEVICE_OBJECT DeviceObject,
    _Inout_ PIRP Irp)
{
    PVDISK_HANDLE Handle = IoGetCurrentIrpStackLocation(Irp)->FileObject->FsContext;

    UNREFERENCED_PARAMETER(DeviceObject);
    ASSERT(Handle != NULL);

    VdiskAcquire();
    if (Handle->Attachment != NULL)
    {
        ASSERT(Handle->Attachment->Owner == Handle);
        if (Handle->Attachment->Permanent)
        {
            Handle->Attachment->Owner = NULL;
            Handle->Attachment = NULL;
        }
        else
        {
            VdiskDetachLocked(Handle->Attachment);
            ASSERT(Handle->Attachment == NULL);
        }
    }
    if (Handle->FileObject != NULL)
    {
        ObDereferenceObject(Handle->FileObject);
        ZwClose(Handle->FileHandle);
        Handle->FileObject = NULL;
        Handle->FileHandle = NULL;
    }
    VdiskRelease();

    Irp->IoStatus.Status = STATUS_SUCCESS;
    Irp->IoStatus.Information = 0;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return STATUS_SUCCESS;
}

static
NTSTATUS
NTAPI
VdiskClose(
    _In_ PDEVICE_OBJECT DeviceObject,
    _Inout_ PIRP Irp)
{
    PVDISK_HANDLE Handle = IoGetCurrentIrpStackLocation(Irp)->FileObject->FsContext;

    UNREFERENCED_PARAMETER(DeviceObject);

    if (Handle != NULL)
    {
        ASSERT(Handle->Attachment == NULL && Handle->FileObject == NULL);
        ExFreePoolWithTag(Handle, VDISK_TAG);
    }

    Irp->IoStatus.Status = STATUS_SUCCESS;
    Irp->IoStatus.Information = 0;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return STATUS_SUCCESS;
}

static
NTSTATUS
NTAPI
VdiskDeviceControl(
    _In_ PDEVICE_OBJECT DeviceObject,
    _Inout_ PIRP Irp)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    PVDISK_HANDLE Handle = Stack->FileObject->FsContext;
    PVDISK_ATTACHMENT Attachment;
    PVDISK_QUERY Query;
    ULONG InputLength = Stack->Parameters.DeviceIoControl.InputBufferLength;
    ULONG OutputLength = Stack->Parameters.DeviceIoControl.OutputBufferLength;
    NTSTATUS Status;

    UNREFERENCED_PARAMETER(DeviceObject);
    ASSERT(Handle != NULL);

    Irp->IoStatus.Information = 0;
    VdiskAcquire();
    switch (Stack->Parameters.DeviceIoControl.IoControlCode)
    {
        case IOCTL_VDISK_OPEN:
            Status = VdiskOpen(Handle, Irp, InputLength);
            break;

        case IOCTL_VDISK_ATTACH:
            Status = VdiskAttach(Handle, Irp, InputLength);
            break;

        case IOCTL_VDISK_DETACH:
            Attachment = VdiskFindAttachment(Handle);
            if (Attachment == NULL)
            {
                Status = STATUS_DEVICE_NOT_READY;
                break;
            }
            VdiskDetachLocked(Attachment);
            Status = STATUS_SUCCESS;
            break;

        case IOCTL_VDISK_QUERY:
            if (OutputLength < sizeof(VDISK_QUERY))
            {
                Status = STATUS_BUFFER_TOO_SMALL;
                break;
            }
            if (Handle->FileObject == NULL)
            {
                Status = STATUS_INVALID_DEVICE_REQUEST;
                break;
            }
            Query = Irp->AssociatedIrp.SystemBuffer;
            RtlZeroMemory(Query, sizeof(*Query));
            Query->FileSize = Handle->FileSize;
            Query->Type = Handle->Type;
            Attachment = VdiskFindAttachment(Handle);
            if (Attachment != NULL)
            {
                Query->Attached = TRUE;
                Query->DeviceNumber = Attachment->DeviceNumber;
            }
            Irp->IoStatus.Information = sizeof(*Query);
            Status = STATUS_SUCCESS;
            break;

        default:
            Status = STATUS_INVALID_DEVICE_REQUEST;
            break;
    }
    VdiskRelease();

    Irp->IoStatus.Status = Status;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return Status;
}

NTSTATUS
NTAPI
DriverEntry(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_ PUNICODE_STRING RegistryPath)
{
    static const UNICODE_STRING DeviceName = RTL_CONSTANT_STRING(VDISK_DEVICE_NAME);
    NTSTATUS Status;

    UNREFERENCED_PARAMETER(RegistryPath);

    ExInitializeResourceLite(&VdiskLock);
    InitializeListHead(&VdiskAttachments);
    KeInitializeEvent(&VdiskArrivalEvent, NotificationEvent, FALSE);

    Status = IoCreateDeviceSecure(DriverObject,
                                  0,
                                  (PUNICODE_STRING)&DeviceName,
                                  FILE_DEVICE_UNKNOWN,
                                  FILE_DEVICE_SECURE_OPEN,
                                  FALSE,
                                  &VdiskSddl,
                                  NULL,
                                  &VdiskControlDevice);
    if (!NT_SUCCESS(Status))
    {
        ExDeleteResourceLite(&VdiskLock);
        return Status;
    }

    VdiskEjectWorkItem = IoAllocateWorkItem(VdiskControlDevice);
    if (VdiskEjectWorkItem != NULL)
    {
        Status = IoRegisterPlugPlayNotification(EventCategoryDeviceInterfaceChange,
                                                0,
                                                (PVOID)&GUID_DEVINTERFACE_CDROM,
                                                DriverObject,
                                                VdiskInterfaceArrival,
                                                NULL,
                                                &VdiskNotificationEntry);
    }
    else
    {
        Status = STATUS_INSUFFICIENT_RESOURCES;
    }
    if (!NT_SUCCESS(Status))
    {
        if (VdiskEjectWorkItem != NULL)
            IoFreeWorkItem(VdiskEjectWorkItem);
        IoDeleteDevice(VdiskControlDevice);
        ExDeleteResourceLite(&VdiskLock);
        return Status;
    }

    DriverObject->MajorFunction[IRP_MJ_CREATE] = VdiskCreate;
    DriverObject->MajorFunction[IRP_MJ_CLEANUP] = VdiskCleanup;
    DriverObject->MajorFunction[IRP_MJ_CLOSE] = VdiskClose;
    DriverObject->MajorFunction[IRP_MJ_DEVICE_CONTROL] = VdiskDeviceControl;
    VdiskControlDevice->Flags &= ~DO_DEVICE_INITIALIZING;
    return STATUS_SUCCESS;
}
