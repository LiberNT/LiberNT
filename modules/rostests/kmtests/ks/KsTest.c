/*
 * PROJECT:     LiberNT Kernel-Mode Tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Requests the tests of ks.sys send
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "KsTest.h"

NTKERNELAPI
NTSTATUS
NTAPI
IoCreateDriver(
    _In_opt_ PUNICODE_STRING DriverName,
    _In_ PDRIVER_INITIALIZE InitializationFunction);

NTKERNELAPI
VOID
NTAPI
IoDeleteDriver(
    _In_ PDRIVER_OBJECT DriverObject);

const GUID GUID_NULL = { STATIC_GUID_NULL };
const GUID KSPROPSETID_Pin = { STATIC_KSPROPSETID_Pin };
const GUID KSPROPSETID_Topology = { STATIC_KSPROPSETID_Topology };
const GUID KSPROPSETID_Clock = { STATIC_KSPROPSETID_Clock };
const GUID KSPROPSETID_StreamAllocator = { STATIC_KSPROPSETID_StreamAllocator };
const GUID KSMETHODSETID_StreamAllocator = { STATIC_KSMETHODSETID_StreamAllocator };
const GUID KSINTERFACESETID_Standard = { STATIC_KSINTERFACESETID_Standard };
const GUID KSMEDIUMSETID_Standard = { STATIC_KSMEDIUMSETID_Standard };

static PDRIVER_OBJECT KstDriver;
static PDEVICE_OBJECT KstDevice;
static PDEVICE_OBJECT KstLower;
static HANDLE KstRoot;
static KST_HANDLER *KstCreateHandler;
static KST_HANDLER *KstControlHandler;
static KSOBJECT_HEADER KstRootHeader;
static KSOBJECT_CREATE_ITEM KstItem;
static PDEVICE_OBJECT KstPnpDevice;
static PFILE_OBJECT KstPnpFile;

BOOLEAN
KstUsePnpDevice(VOID)
{
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"\\Device\\Harddisk0\\DR0");
    NTSTATUS Status;

    Status = IoGetDeviceObjectPointer(&Name, FILE_READ_ATTRIBUTES, &KstPnpFile, &KstPnpDevice);
    if (!skip(NT_SUCCESS(Status), "There is no disk: 0x%lx\n", Status))
        return TRUE;
    KstPnpDevice = NULL;
    return FALSE;
}

VOID
KstReleasePnpDevice(VOID)
{
    KstPnpDevice = NULL;
    ObDereferenceObject(KstPnpFile);
}

static
NTSTATUS
KstComplete(
    _In_ PIRP Irp,
    _In_ NTSTATUS Status)
{
    Irp->IoStatus.Status = Status;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return Status;
}

static
NTSTATUS
NTAPI
KstRootControl(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp)
{
    UNREFERENCED_PARAMETER(DeviceObject);

    Irp->IoStatus.Information = 0;
    return KstComplete(Irp, KstControlHandler(Irp));
}

static
NTSTATUS
NTAPI
KstRootClose(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp)
{
    UNREFERENCED_PARAMETER(DeviceObject);

    KsFreeObjectHeader(KstRootHeader);
    return KstComplete(Irp, STATUS_SUCCESS);
}

static const KSDISPATCH_TABLE KstRootTable =
{
    KstRootControl, KsDispatchInvalidDeviceRequest, KsDispatchInvalidDeviceRequest, KsDispatchInvalidDeviceRequest, KstRootClose,
    KsDispatchQuerySecurity, KsDispatchSetSecurity,
    KsDispatchFastIoDeviceControlFailure, KsDispatchFastReadFailure, KsDispatchFastReadFailure
};

/* The routines for create requests expect the item that the class driver would have found */
static
NTSTATUS
NTAPI
KstDispatch(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp)
{
    PIO_STACK_LOCATION IoStack = IoGetCurrentIrpStackLocation(Irp);
    NTSTATUS Status = STATUS_SUCCESS;

    /* The device below is asked for interfaces that it does not have */
    if (IoStack->MajorFunction == IRP_MJ_PNP)
        return KstComplete(Irp, Irp->IoStatus.Status);
    if (IoStack->MajorFunction != IRP_MJ_CREATE)
    {
        if (IoStack->MajorFunction != IRP_MJ_CLEANUP && IoStack->FileObject->FsContext != NULL)
            return KsDispatchIrp(DeviceObject, Irp);
        return KstComplete(Irp, STATUS_SUCCESS);
    }
    Irp->IoStatus.Information = 0;
    KSCREATE_ITEM_IRP_STORAGE(Irp) = &KstItem;
    if (IoStack->FileObject->RelatedFileObject != NULL)
        return KstComplete(Irp, KstCreateHandler(Irp));
    Status = KsAllocateObjectHeader(&KstRootHeader, 0, NULL, Irp, &KstRootTable);
    if (NT_SUCCESS(Status))
        IoStack->FileObject->FsContext = &KstRootHeader;
    return KstComplete(Irp, Status);
}

static
NTSTATUS
NTAPI
KstDriverEntry(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_ PUNICODE_STRING RegistryPath)
{
    UNREFERENCED_PARAMETER(RegistryPath);

    DriverObject->MajorFunction[IRP_MJ_CREATE] = KstDispatch;
    DriverObject->MajorFunction[IRP_MJ_CLEANUP] = KstDispatch;
    DriverObject->MajorFunction[IRP_MJ_CLOSE] = KstDispatch;
    DriverObject->MajorFunction[IRP_MJ_DEVICE_CONTROL] = KstDispatch;
    DriverObject->MajorFunction[IRP_MJ_READ] = KstDispatch;
    DriverObject->MajorFunction[IRP_MJ_WRITE] = KstDispatch;
    DriverObject->MajorFunction[IRP_MJ_PNP] = KstDispatch;
    KstDriver = DriverObject;
    return STATUS_SUCCESS;
}

static
NTSTATUS
KstOpenName(
    _In_opt_ HANDLE Root,
    _In_ PUNICODE_STRING Name,
    _Out_ PHANDLE Handle)
{
    OBJECT_ATTRIBUTES Attributes;
    IO_STATUS_BLOCK IoStatus;

    InitializeObjectAttributes(&Attributes, Name, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, Root, NULL);
    return ZwCreateFile(Handle, GENERIC_READ | GENERIC_WRITE, &Attributes, &IoStatus, NULL, 0, 0, FILE_OPEN, 0, NULL, 0);
}

BOOLEAN
KstStartDevice(VOID)
{
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"\\Device\\KstTest");
    NTSTATUS Status;

    KstDriver = NULL;
    KstDevice = NULL;
    KstLower = NULL;
    KstRoot = NULL;
    RtlZeroMemory(&KstItem, sizeof(KstItem));
    KstItem.Create = KstDispatch;
    Status = IoCreateDriver(NULL, KstDriverEntry);
    if (skip(NT_SUCCESS(Status), "There is no driver: 0x%lx\n", Status))
        return FALSE;
    Status = IoCreateDevice(KstDriver, sizeof(KSDEVICE_HEADER), &Name, FILE_DEVICE_KS, 0, FALSE, &KstDevice);
    if (NT_SUCCESS(Status))
    {
        *(KSDEVICE_HEADER *)KstDevice->DeviceExtension = NULL;
        Status = KsAllocateDeviceHeader(KstDevice->DeviceExtension, 0, NULL);
    }
    if (NT_SUCCESS(Status))
        Status = IoCreateDevice(KstDriver, 0, NULL, FILE_DEVICE_UNKNOWN, 0, FALSE, &KstLower);
    if (NT_SUCCESS(Status))
    {
        KsSetDevicePnpAndBaseObject(*(KSDEVICE_HEADER *)KstDevice->DeviceExtension, KstLower, KstDevice);
        KstDevice->Flags &= ~DO_DEVICE_INITIALIZING;
        Status = KstOpenName(NULL, &Name, &KstRoot);
    }
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
        return TRUE;
    KstStopDevice();
    return FALSE;
}

VOID
KstStopDevice(VOID)
{
    if (KstRoot != NULL)
        ObCloseHandle(KstRoot, KernelMode);
    if (KstDevice != NULL)
    {
        if (*(KSDEVICE_HEADER *)KstDevice->DeviceExtension != NULL)
            KsFreeDeviceHeader(*(KSDEVICE_HEADER *)KstDevice->DeviceExtension);
        IoDeleteDevice(KstDevice);
    }
    if (KstLower != NULL)
        IoDeleteDevice(KstLower);
    IoDeleteDriver(KstDriver);
}

NTSTATUS
KstDeviceCall(
    _In_ KST_HANDLER *Handler,
    _In_ ULONG ControlCode,
    _Inout_updates_bytes_opt_(Length) PVOID Output,
    _In_ ULONG Length,
    _Out_ PULONG Information)
{
    PFILE_OBJECT Object;
    NTSTATUS Status;

    *Information = 0;
    Status = ObReferenceObjectByHandle(KstRoot, 0, *IoFileObjectType, KernelMode, (PVOID *)&Object, NULL);
    if (!NT_SUCCESS(Status))
        return Status;
    KstControlHandler = Handler;
    Status = KsSynchronousIoControlDevice(Object, KernelMode, ControlCode, NULL, 0, Output, Length, Information);
    ObDereferenceObject(Object);
    return Status;
}

NTSTATUS
KstOpen(
    _In_ KST_HANDLER *Handler,
    _In_ PCWSTR ClassName,
    _In_reads_bytes_(Length) const VOID *Parameters,
    _In_ ULONG Length,
    _Out_opt_ PKST_FILE File)
{
    ULONG ClassLength = (ULONG)wcslen(ClassName) * sizeof(WCHAR);
    KST_FILE Opened = { NULL, NULL };
    UNICODE_STRING Name;
    NTSTATUS Status;

    if (File != NULL)
        *File = Opened;
    Name.Length = Name.MaximumLength = (USHORT)(ClassLength + sizeof(WCHAR) + Length);
    Name.Buffer = ExAllocatePoolWithTag(PagedPool, Name.Length, 'tsKK');
    if (Name.Buffer == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    RtlCopyMemory(Name.Buffer, ClassName, ClassLength);
    Name.Buffer[ClassLength / sizeof(WCHAR)] = OBJ_NAME_PATH_SEPARATOR;
    RtlCopyMemory(Name.Buffer + ClassLength / sizeof(WCHAR) + 1, Parameters, Length);
    KstCreateHandler = Handler;
    RtlInitUnicodeString(&KstItem.ObjectClass, ClassName);
    Status = KstOpenName(KstRoot, &Name, &Opened.Handle);
    ExFreePoolWithTag(Name.Buffer, 'tsKK');
    if (!NT_SUCCESS(Status))
        return Status;

    Status = ObReferenceObjectByHandle(Opened.Handle, 0, *IoFileObjectType, KernelMode, (PVOID *)&Opened.Object, NULL);
    if (File != NULL && NT_SUCCESS(Status))
        *File = Opened;
    else
        KstClose(&Opened);
    return Status;
}

VOID
KstClose(
    _Inout_ PKST_FILE File)
{
    if (File->Object != NULL)
        ObDereferenceObject(File->Object);
    if (File->Handle != NULL)
        ObCloseHandle(File->Handle, KernelMode);
    RtlZeroMemory(File, sizeof(*File));
}

NTSTATUS
KstObjectCall(
    _In_ const KST_FILE *File,
    _In_ ULONG ControlCode,
    _In_reads_bytes_opt_(InputLength) PVOID Input,
    _In_ ULONG InputLength,
    _Inout_updates_bytes_opt_(OutputLength) PVOID Output,
    _In_ ULONG OutputLength,
    _Out_ PULONG Information)
{
    *Information = 0;
    return KsSynchronousIoControlDevice(File->Object, KernelMode, ControlCode, Input, InputLength, Output, OutputLength, Information);
}

PIO_SECURITY_CONTEXT
KstSecurityContext(VOID)
{
    static SECURITY_QUALITY_OF_SERVICE Quality = { sizeof(Quality), SecurityImpersonation, SECURITY_STATIC_TRACKING, FALSE };
    static IO_SECURITY_CONTEXT Context;
    static ACCESS_STATE Access;

    RtlZeroMemory(&Access, sizeof(Access));
    Access.OriginalDesiredAccess = FILE_READ_DATA;
    Access.PreviouslyGrantedAccess = FILE_READ_DATA;
    Context.SecurityQos = &Quality;
    Context.AccessState = &Access;
    Context.DesiredAccess = FILE_READ_DATA;
    return &Context;
}

NTSTATUS
KstIoControl(
    _In_ KST_HANDLER *Handler,
    _In_ ULONG ControlCode,
    _In_reads_bytes_opt_(InputLength) PVOID Input,
    _In_ ULONG InputLength,
    _Inout_updates_bytes_opt_(OutputLength) PVOID Output,
    _In_ ULONG OutputLength,
    _Out_ PULONG_PTR Information)
{
    PIO_STACK_LOCATION IoStack;
    NTSTATUS Status;
    PIRP Irp;

    *Information = MAXULONG_PTR;
    Irp = IoAllocateIrp(1, FALSE);
    if (Irp == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    IoSetNextIrpStackLocation(Irp);
    IoStack = IoGetCurrentIrpStackLocation(Irp);
    IoStack->MajorFunction = IRP_MJ_DEVICE_CONTROL;
    IoStack->DeviceObject = KstPnpDevice;
    IoStack->Parameters.DeviceIoControl.IoControlCode = ControlCode;
    IoStack->Parameters.DeviceIoControl.Type3InputBuffer = Input;
    IoStack->Parameters.DeviceIoControl.InputBufferLength = InputLength;
    IoStack->Parameters.DeviceIoControl.OutputBufferLength = OutputLength;
    Irp->RequestorMode = KernelMode;
    Irp->UserBuffer = Output;

    Status = Handler(Irp);
    *Information = Irp->IoStatus.Information;
    if (Irp->AssociatedIrp.SystemBuffer != NULL)
    {
        if ((Irp->Flags & IRP_INPUT_OPERATION) != 0 && !NT_ERROR(Status) && *Information <= OutputLength)
            RtlCopyMemory(Output, Irp->AssociatedIrp.SystemBuffer, *Information);
        ExFreePool(Irp->AssociatedIrp.SystemBuffer);
    }
    IoFreeIrp(Irp);
    return Status;
}
