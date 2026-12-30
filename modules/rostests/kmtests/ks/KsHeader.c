/*
 * PROJECT:     LiberNT Kernel-Mode Tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Contract of the device and object headers of ks.sys
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "KsTest.h"

typedef struct _HEADER_EXTENSION
{
    KSDEVICE_HEADER Header;
} HEADER_EXTENSION, *PHEADER_EXTENSION;

typedef struct _HEADER_OBJECT
{
    KSOBJECT_HEADER Header;
} HEADER_OBJECT, *PHEADER_OBJECT;

static const GUID NoSetId = { 0x8c2f6e4d, 0xa075, 0x414c, { 0xad, 0x93, 0x4f, 0x50, 0x61, 0x72, 0x83, 0x94 } };
static PDEVICE_OBJECT HeaderDevice;
static DRIVER_OBJECT HeaderDriver;
static FAST_IO_DISPATCH HeaderFastIo;
static PKSOBJECT_CREATE_ITEM CreatedItem;
static PVOID CreatedContext;
static ULONG CreateCalls;
static ULONG DispatchCalls[IRP_MJ_MAXIMUM_FUNCTION + 1];
static ULONG FreeCalls;
static PKSOBJECT_CREATE_ITEM FreedItem;
static HEADER_OBJECT HeaderObject;
static KSOBJECT_CREATE_ITEM ChildItems[1];

static
NTSTATUS
NTAPI
HeaderDispatch(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp)
{
    UNREFERENCED_PARAMETER(DeviceObject);

    DispatchCalls[IoGetCurrentIrpStackLocation(Irp)->MajorFunction]++;
    Irp->IoStatus.Status = STATUS_SUCCESS;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return STATUS_SUCCESS;
}

static const KSDISPATCH_TABLE HeaderTable =
{
    HeaderDispatch, HeaderDispatch, HeaderDispatch, HeaderDispatch, HeaderDispatch,
    KsDispatchQuerySecurity, KsDispatchSetSecurity,
    KsDispatchFastIoDeviceControlFailure, KsDispatchFastReadFailure, KsDispatchFastReadFailure
};

static
NTSTATUS
NTAPI
HeaderCreate(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp)
{
    NTSTATUS Status;

    ok_eq_pointer(DeviceObject, HeaderDevice);
    CreateCalls++;
    CreatedItem = KSCREATE_ITEM_IRP_STORAGE(Irp);
    CreatedContext = CreatedItem->Context;
    Status = KsAllocateObjectHeader(&HeaderObject.Header, RTL_NUMBER_OF(ChildItems), ChildItems, Irp, &HeaderTable);
    if (NT_SUCCESS(Status))
        IoGetCurrentIrpStackLocation(Irp)->FileObject->FsContext = &HeaderObject;
    Irp->IoStatus.Status = Status;
    Irp->IoStatus.Information = 0;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return Status;
}

static
NTSTATUS
NTAPI
ChildCreate(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp)
{
    UNREFERENCED_PARAMETER(DeviceObject);

    CreateCalls++;
    CreatedItem = KSCREATE_ITEM_IRP_STORAGE(Irp);
    Irp->IoStatus.Status = STATUS_SUCCESS;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return STATUS_SUCCESS;
}

static
VOID
NTAPI
HeaderItemFree(
    _In_ PKSOBJECT_CREATE_ITEM CreateItem)
{
    FreeCalls++;
    FreedItem = CreateItem;
}

static
NTSTATUS
NTAPI
HeaderCompletion(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp,
    _In_opt_ PVOID Context)
{
    UNREFERENCED_PARAMETER(DeviceObject);
    UNREFERENCED_PARAMETER(Irp);

    (*(PULONG)Context)++;
    return STATUS_MORE_PROCESSING_REQUIRED;
}

/* Calls the major function handler the way the I/O manager does and returns the status the IRP was completed with */
static
NTSTATUS
HeaderCall(
    _In_ UCHAR Major,
    _In_ PFILE_OBJECT FileObject,
    _In_ ULONG ControlCode,
    _In_opt_ PVOID Input,
    _In_ ULONG InputLength,
    _Inout_opt_ PVOID Output,
    _In_ ULONG OutputLength,
    _Out_ PULONG_PTR Information)
{
    PIO_STACK_LOCATION IoStack;
    ULONG Completions = 0;
    NTSTATUS Status;
    PIRP Irp;

    *Information = MAXULONG_PTR;
    Irp = IoAllocateIrp(2, FALSE);
    if (Irp == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    IoSetNextIrpStackLocation(Irp);
    IoStack = IoGetNextIrpStackLocation(Irp);
    IoStack->MajorFunction = Major;
    IoStack->FileObject = FileObject;
    IoStack->DeviceObject = HeaderDevice;
    Irp->RequestorMode = KernelMode;
    Irp->UserBuffer = Output;
    Irp->Tail.Overlay.Thread = PsGetCurrentThread();
    if (Major == IRP_MJ_CREATE)
        IoStack->Parameters.Create.SecurityContext = KstSecurityContext();
    if (Major == IRP_MJ_DEVICE_CONTROL)
    {
        IoStack->Parameters.DeviceIoControl.IoControlCode = ControlCode;
        IoStack->Parameters.DeviceIoControl.Type3InputBuffer = Input;
        IoStack->Parameters.DeviceIoControl.InputBufferLength = InputLength;
        IoStack->Parameters.DeviceIoControl.OutputBufferLength = OutputLength;
    }
    IoSetCompletionRoutine(Irp, HeaderCompletion, &Completions, TRUE, TRUE, TRUE);
    IoSetNextIrpStackLocation(Irp);

    Status = HeaderDriver.MajorFunction[Major](HeaderDevice, Irp);
    ok_eq_ulong(Completions, 1UL);
    ok_eq_hex(Irp->IoStatus.Status, Status);
    *Information = Irp->IoStatus.Information;
    if (Irp->AssociatedIrp.SystemBuffer != NULL)
        ExFreePool(Irp->AssociatedIrp.SystemBuffer);
    IoFreeIrp(Irp);
    return Status;
}

static
NTSTATUS
HeaderOpen(
    _In_ PCWSTR Name,
    _In_opt_ PFILE_OBJECT Parent,
    _Out_ PFILE_OBJECT FileObject)
{
    ULONG_PTR Information;

    RtlZeroMemory(FileObject, sizeof(*FileObject));
    FileObject->Type = IO_TYPE_FILE;
    FileObject->Size = sizeof(*FileObject);
    FileObject->DeviceObject = HeaderDevice;
    FileObject->RelatedFileObject = Parent;
    RtlInitUnicodeString(&FileObject->FileName, Name);
    CreateCalls = 0;
    CreatedItem = NULL;
    return HeaderCall(IRP_MJ_CREATE, FileObject, 0, NULL, 0, NULL, 0, &Information);
}

static
VOID
TestHandlers(VOID)
{
    ULONG i;

    ok_eq_hex(KsSetMajorFunctionHandler(&HeaderDriver, KSDISPATCH_FASTIO | IRP_MJ_READ), STATUS_SUCCESS);
    ok_eq_hex(KsSetMajorFunctionHandler(&HeaderDriver, KSDISPATCH_FASTIO | IRP_MJ_WRITE), STATUS_SUCCESS);
    ok_eq_hex(KsSetMajorFunctionHandler(&HeaderDriver, KSDISPATCH_FASTIO | IRP_MJ_DEVICE_CONTROL), STATUS_SUCCESS);
    ok_eq_hex(KsSetMajorFunctionHandler(&HeaderDriver, IRP_MJ_CLEANUP), STATUS_INVALID_PARAMETER);
    ok_eq_hex(KsSetMajorFunctionHandler(&HeaderDriver, KSDISPATCH_FASTIO | IRP_MJ_CREATE), STATUS_INVALID_PARAMETER);
    for (i = 0; i <= IRP_MJ_MAXIMUM_FUNCTION; i++)
    {
        BOOLEAN Expected = i == IRP_MJ_CREATE || i == IRP_MJ_CLOSE || i == IRP_MJ_READ || i == IRP_MJ_WRITE ||
                           i == IRP_MJ_FLUSH_BUFFERS || i == IRP_MJ_DEVICE_CONTROL || i == IRP_MJ_QUERY_SECURITY ||
                           i == IRP_MJ_SET_SECURITY;

        ok((HeaderDriver.MajorFunction[i] != NULL) == Expected, "Major function %lu\n", i);
    }
    ok(HeaderFastIo.FastIoRead != NULL, "No fast read\n");
    ok(HeaderFastIo.FastIoWrite != NULL, "No fast write\n");
    ok(HeaderFastIo.FastIoDeviceControl != NULL, "No fast device control\n");
}

static
VOID
TestCreateItems(VOID)
{
    PHEADER_EXTENSION Extension = HeaderDevice->DeviceExtension;
    UNICODE_STRING Third = RTL_CONSTANT_STRING(L"Third"), None = RTL_CONSTANT_STRING(L"None");
    KSOBJECT_CREATE_ITEM Slots[2], Item;
    FILE_OBJECT FileObject;

    RtlZeroMemory(Slots, sizeof(Slots));
    ok_eq_hex(KsAllocateDeviceHeader(&Extension->Header, RTL_NUMBER_OF(Slots), Slots), STATUS_SUCCESS);
    ok_bool_true(KsiQueryObjectCreateItemsPresent(Extension->Header), "Empty slots");
    ok_eq_hex(HeaderOpen(L"\\First", NULL, &FileObject), STATUS_OBJECT_NAME_NOT_FOUND);

    ok_eq_hex(KsAddObjectCreateItemToDeviceHeader(Extension->Header, HeaderCreate, (PVOID)1, L"First", NULL), STATUS_SUCCESS);
    ok_bool_true(KsiQueryObjectCreateItemsPresent(Extension->Header), "One item");
    ok_eq_hex(KsAddObjectCreateItemToDeviceHeader(Extension->Header, HeaderCreate, (PVOID)2, L"Second", NULL), STATUS_SUCCESS);
    ok_eq_hex(KsAddObjectCreateItemToDeviceHeader(Extension->Header, HeaderCreate, (PVOID)3, L"Third", NULL), STATUS_ALLOTTED_SPACE_EXCEEDED);
    ok_eq_wstr(Slots[0].ObjectClass.Buffer, L"First");
    ok_eq_wstr(Slots[1].ObjectClass.Buffer, L"Second");
    ok_eq_pointer(Slots[1].Context, (PVOID)2);

    /* An allocated item is a copy, and its callback runs when it is freed */
    RtlZeroMemory(&Item, sizeof(Item));
    Item.Create = HeaderCreate;
    Item.Context = (PVOID)3;
    Item.ObjectClass = Third;
    FreeCalls = 0;
    ok_eq_hex(KsAllocateObjectCreateItem(Extension->Header, &Item, TRUE, HeaderItemFree), STATUS_SUCCESS);
    ok_eq_hex(HeaderOpen(L"\\Third", NULL, &FileObject), STATUS_SUCCESS);
    ok_eq_pointer(CreatedContext, (PVOID)3);
    ok(CreatedItem != &Item, "The item was not copied\n");
    KsFreeObjectHeader(HeaderObject.Header);
    ok_eq_hex(KsFreeObjectCreateItem(Extension->Header, &None), STATUS_OBJECT_NAME_NOT_FOUND);
    ok_eq_ulong(FreeCalls, 0UL);
    ok_eq_hex(KsFreeObjectCreateItem(Extension->Header, &Third), STATUS_SUCCESS);
    ok_eq_ulong(FreeCalls, 1UL);
    ok_eq_pointer(FreedItem, CreatedItem);
    ok_eq_hex(KsFreeObjectCreateItem(Extension->Header, &Third), STATUS_OBJECT_NAME_NOT_FOUND);

    ok_eq_hex(KsAllocateObjectCreateItem(Extension->Header, &Item, FALSE, NULL), STATUS_SUCCESS);
    ok_eq_hex(HeaderOpen(L"\\Third", NULL, &FileObject), STATUS_SUCCESS);
    ok_eq_pointer(CreatedItem, &Item);
    KsFreeObjectHeader(HeaderObject.Header);
    ok_eq_hex(KsFreeObjectCreateItemsByContext(Extension->Header, (PVOID)4), STATUS_OBJECT_NAME_NOT_FOUND);
    ok_eq_hex(KsFreeObjectCreateItemsByContext(Extension->Header, (PVOID)3), STATUS_SUCCESS);
    ok_eq_hex(HeaderOpen(L"\\Third", NULL, &FileObject), STATUS_OBJECT_NAME_NOT_FOUND);
    ok_eq_ulong(FreeCalls, 1UL);

    /* Freeing the header frees the items that are left */
    ok_eq_hex(KsAllocateObjectCreateItem(Extension->Header, &Item, TRUE, HeaderItemFree), STATUS_SUCCESS);
    KsFreeDeviceHeader(Extension->Header);
    ok_eq_ulong(FreeCalls, 2UL);
}

static
VOID
TestObjects(VOID)
{
    PHEADER_EXTENSION Extension = HeaderDevice->DeviceExtension;
    FILE_OBJECT FileObject, Child;
    KSOBJECT_CREATE_ITEM Slots[3];
    ULONG_PTR Information;

    RtlZeroMemory(Slots, sizeof(Slots));
    Slots[0].Create = HeaderCreate;
    RtlInitUnicodeString(&Slots[0].ObjectClass, L"Class");
    Slots[1].Create = HeaderCreate;
    RtlInitUnicodeString(&Slots[1].ObjectClass, L"Plain");
    Slots[1].Flags = KSCREATE_ITEM_NOPARAMETERS;
    RtlZeroMemory(ChildItems, sizeof(ChildItems));
    ok_eq_hex(KsAllocateDeviceHeader(&Extension->Header, RTL_NUMBER_OF(Slots), Slots), STATUS_SUCCESS);

    ok_eq_hex(HeaderOpen(L"\\Class\\with parameters", NULL, &FileObject), STATUS_SUCCESS);
    ok_eq_ulong(CreateCalls, 1UL);
    ok_eq_pointer(CreatedItem, &Slots[0]);
    KsFreeObjectHeader(HeaderObject.Header);
    ok_eq_hex(HeaderOpen(L"\\cLASS", NULL, &FileObject), STATUS_SUCCESS);
    KsFreeObjectHeader(HeaderObject.Header);
    ok_eq_hex(HeaderOpen(L"\\Classes", NULL, &FileObject), STATUS_OBJECT_NAME_NOT_FOUND);
    ok_eq_hex(HeaderOpen(L"\\Plain", NULL, &FileObject), STATUS_SUCCESS);
    KsFreeObjectHeader(HeaderObject.Header);
    ok_eq_hex(HeaderOpen(L"\\Plain\\with parameters", NULL, &FileObject), STATUS_OBJECT_NAME_NOT_FOUND);
    ok_eq_ulong(CreateCalls, 0UL);

    /* A wildcard takes what nothing else does, wherever it is in the list */
    Slots[2] = Slots[0];
    Slots[0].Flags = KSCREATE_ITEM_WILDCARD;
    RtlInitUnicodeString(&Slots[0].ObjectClass, L"");
    ok_eq_hex(HeaderOpen(L"\\Anything", NULL, &FileObject), STATUS_SUCCESS);
    ok_eq_pointer(CreatedItem, &Slots[0]);
    KsFreeObjectHeader(HeaderObject.Header);
    ok_eq_hex(HeaderOpen(L"\\Class", NULL, &FileObject), STATUS_SUCCESS);
    ok_eq_pointer(CreatedItem, &Slots[2]);

    ok_eq_pointer(*(const KSDISPATCH_TABLE **)HeaderObject.Header, &HeaderTable);
    ok_eq_pointer(KsQueryObjectCreateItem(HeaderObject.Header), &Slots[2]);
    ok_eq_hex(HeaderCall(IRP_MJ_READ, &FileObject, 0, NULL, 0, NULL, 0, &Information), STATUS_SUCCESS);
    ok_eq_hex(HeaderCall(IRP_MJ_WRITE, &FileObject, 0, NULL, 0, NULL, 0, &Information), STATUS_SUCCESS);
    ok_eq_hex(HeaderCall(IRP_MJ_FLUSH_BUFFERS, &FileObject, 0, NULL, 0, NULL, 0, &Information), STATUS_SUCCESS);
    ok_eq_hex(HeaderCall(IRP_MJ_DEVICE_CONTROL, &FileObject, 0, NULL, 0, NULL, 0, &Information), STATUS_SUCCESS);
    ok_eq_hex(HeaderCall(IRP_MJ_QUERY_SECURITY, &FileObject, 0, NULL, 0, NULL, 0, &Information), STATUS_NO_SECURITY_ON_OBJECT);
    ok_eq_ulong(DispatchCalls[IRP_MJ_READ], 1UL);
    ok_eq_ulong(DispatchCalls[IRP_MJ_WRITE], 1UL);
    ok_eq_ulong(DispatchCalls[IRP_MJ_FLUSH_BUFFERS], 1UL);
    ok_eq_ulong(DispatchCalls[IRP_MJ_DEVICE_CONTROL], 1UL);

    /* A create below an object uses the items of that object */
    ok_eq_hex(HeaderOpen(L"Child\\data", &FileObject, &Child), STATUS_OBJECT_NAME_NOT_FOUND);
    ok_eq_hex(KsAddObjectCreateItemToObjectHeader(HeaderObject.Header, ChildCreate, NULL, L"Child", NULL), STATUS_SUCCESS);
    ok_eq_hex(KsAddObjectCreateItemToObjectHeader(HeaderObject.Header, ChildCreate, NULL, L"More", NULL), STATUS_ALLOTTED_SPACE_EXCEEDED);
    ok_eq_hex(HeaderOpen(L"Child\\data", &FileObject, &Child), STATUS_SUCCESS);
    ok_eq_pointer(CreatedItem, &ChildItems[0]);
    ok_eq_hex(HeaderCall(IRP_MJ_CLOSE, &FileObject, 0, NULL, 0, NULL, 0, &Information), STATUS_SUCCESS);
    ok_eq_ulong(DispatchCalls[IRP_MJ_CLOSE], 1UL);
    KsFreeObjectHeader(HeaderObject.Header);
    KsFreeDeviceHeader(Extension->Header);
}

static
VOID
TestStackDepth(VOID)
{
    PHEADER_EXTENSION Extension = HeaderDevice->DeviceExtension;
    PDEVICE_OBJECT Pnp, Target;
    KSOBJECT_CREATE_ITEM Slot;
    FILE_OBJECT FileObject;

    ok_eq_hex(IoCreateDevice(KmtDriverObject, 0, NULL, FILE_DEVICE_UNKNOWN, 0, FALSE, &Pnp), STATUS_SUCCESS);
    ok_eq_hex(IoCreateDevice(KmtDriverObject, 0, NULL, FILE_DEVICE_UNKNOWN, 0, FALSE, &Target), STATUS_SUCCESS);
    Pnp->StackSize = 3;
    Target->StackSize = 7;
    RtlZeroMemory(&Slot, sizeof(Slot));
    Slot.Create = HeaderCreate;
    RtlInitUnicodeString(&Slot.ObjectClass, L"Class");
    ok_eq_hex(KsAllocateDeviceHeader(&Extension->Header, 1, &Slot), STATUS_SUCCESS);
    ok_eq_pointer(KsQueryDevicePnpObject(Extension->Header), NULL);
    KsSetDevicePnpAndBaseObject(Extension->Header, Pnp, HeaderDevice);
    ok_eq_pointer(KsQueryDevicePnpObject(Extension->Header), Pnp);
    KsRecalculateStackDepth(Extension->Header, TRUE);
    ok_eq_int(HeaderDevice->StackSize, 3);
    KsRecalculateStackDepth(Extension->Header, FALSE);
    ok_eq_int(HeaderDevice->StackSize, 4);

    /* A target counts once it is enabled, and no longer when it is disabled or gone */
    ok_eq_hex(HeaderOpen(L"\\Class", NULL, &FileObject), STATUS_SUCCESS);
    KsSetTargetDeviceObject(HeaderObject.Header, Target);
    KsRecalculateStackDepth(Extension->Header, FALSE);
    ok_eq_int(HeaderDevice->StackSize, 4);
    KsSetTargetState(HeaderObject.Header, KSTARGET_STATE_ENABLED);
    KsRecalculateStackDepth(Extension->Header, FALSE);
    ok_eq_int(HeaderDevice->StackSize, 8);
    KsRecalculateStackDepth(Extension->Header, TRUE);
    ok_eq_int(HeaderDevice->StackSize, 7);
    KsSetTargetState(HeaderObject.Header, KSTARGET_STATE_DISABLED);
    KsRecalculateStackDepth(Extension->Header, TRUE);
    ok_eq_int(HeaderDevice->StackSize, 3);
    KsSetTargetState(HeaderObject.Header, KSTARGET_STATE_ENABLED);
    KsSetTargetDeviceObject(HeaderObject.Header, NULL);
    KsRecalculateStackDepth(Extension->Header, TRUE);
    ok_eq_int(HeaderDevice->StackSize, 3);
    KsFreeObjectHeader(HeaderObject.Header);
    KsFreeDeviceHeader(Extension->Header);
    IoDeleteDevice(Target);
    IoDeleteDevice(Pnp);
}

static
VOID
TestDefaults(VOID)
{
    PSECURITY_DESCRIPTOR Descriptor = NULL;
    FILE_OBJECT FileObject;
    ULONG_PTR Information;
    KSPROPERTY Request;
    KSRESET Reset, Value;
    PIRP Irp;

    ok_eq_hex(KsCreateDefaultSecurity(NULL, &Descriptor), STATUS_SUCCESS);
    ok(Descriptor != NULL && RtlValidSecurityDescriptor(Descriptor), "No descriptor\n");
    if (Descriptor != NULL)
        ExFreePool(Descriptor);

    RtlZeroMemory(&FileObject, sizeof(FileObject));
    RtlZeroMemory(&Request, sizeof(Request));
    Request.Set = NoSetId;
    Request.Flags = KSPROPERTY_TYPE_GET;
    HeaderDriver.MajorFunction[IRP_MJ_DEVICE_CONTROL] = KsDefaultDeviceIoCompletion;
    ok_eq_hex(HeaderCall(IRP_MJ_DEVICE_CONTROL, &FileObject, IOCTL_KS_PROPERTY, &Request, sizeof(Request), NULL, 0, &Information), STATUS_PROPSET_NOT_FOUND);
    ok_eq_ulongptr(Information, 0);
    ok_eq_hex(HeaderCall(IRP_MJ_DEVICE_CONTROL, &FileObject, IOCTL_KS_METHOD, &Request, sizeof(Request), NULL, 0, &Information), STATUS_PROPSET_NOT_FOUND);
    ok_eq_hex(HeaderCall(IRP_MJ_DEVICE_CONTROL, &FileObject, IOCTL_KS_ENABLE_EVENT, &Request, sizeof(Request), NULL, 0, &Information), STATUS_PROPSET_NOT_FOUND);
    ok_eq_hex(HeaderCall(IRP_MJ_DEVICE_CONTROL, &FileObject, IOCTL_KS_WRITE_STREAM, NULL, 0, NULL, 0, &Information), STATUS_INVALID_DEVICE_REQUEST);
    HeaderDriver.MajorFunction[IRP_MJ_DEVICE_CONTROL] = KsDispatchInvalidDeviceRequest;
    ok_eq_hex(HeaderCall(IRP_MJ_DEVICE_CONTROL, &FileObject, IOCTL_KS_PROPERTY, &Request, sizeof(Request), NULL, 0, &Information), STATUS_INVALID_DEVICE_REQUEST);

    Irp = IoAllocateIrp(1, FALSE);
    if (Irp == NULL)
        return;
    IoSetNextIrpStackLocation(Irp);
    IoGetCurrentIrpStackLocation(Irp)->Parameters.DeviceIoControl.IoControlCode = IOCTL_KS_RESET_STATE;
    IoGetCurrentIrpStackLocation(Irp)->Parameters.DeviceIoControl.Type3InputBuffer = &Value;
    IoGetCurrentIrpStackLocation(Irp)->Parameters.DeviceIoControl.InputBufferLength = sizeof(Value);
    Irp->RequestorMode = KernelMode;
    Value = KSRESET_END;
    Reset = KSRESET_BEGIN;
    ok_eq_hex(KsAcquireResetValue(Irp, &Reset), STATUS_SUCCESS);
    ok_eq_int(Reset, KSRESET_END);
    IoGetCurrentIrpStackLocation(Irp)->Parameters.DeviceIoControl.InputBufferLength = sizeof(Value) - 1;
    ok_eq_hex(KsAcquireResetValue(Irp, &Reset), STATUS_INVALID_PARAMETER);
    IoFreeIrp(Irp);
}

static
BOOLEAN
HeaderStart(VOID)
{
    NTSTATUS Status;

    Status = IoCreateDevice(KmtDriverObject, sizeof(HEADER_EXTENSION), NULL, FILE_DEVICE_KS, 0, FALSE, &HeaderDevice);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return FALSE;
    HeaderDriver.FastIoDispatch = &HeaderFastIo;
    ok_eq_hex(KsSetMajorFunctionHandler(&HeaderDriver, IRP_MJ_CREATE), STATUS_SUCCESS);
    ok_eq_hex(KsSetMajorFunctionHandler(&HeaderDriver, IRP_MJ_CLOSE), STATUS_SUCCESS);
    ok_eq_hex(KsSetMajorFunctionHandler(&HeaderDriver, IRP_MJ_READ), STATUS_SUCCESS);
    ok_eq_hex(KsSetMajorFunctionHandler(&HeaderDriver, IRP_MJ_WRITE), STATUS_SUCCESS);
    ok_eq_hex(KsSetMajorFunctionHandler(&HeaderDriver, IRP_MJ_FLUSH_BUFFERS), STATUS_SUCCESS);
    ok_eq_hex(KsSetMajorFunctionHandler(&HeaderDriver, IRP_MJ_DEVICE_CONTROL), STATUS_SUCCESS);
    ok_eq_hex(KsSetMajorFunctionHandler(&HeaderDriver, IRP_MJ_QUERY_SECURITY), STATUS_SUCCESS);
    ok_eq_hex(KsSetMajorFunctionHandler(&HeaderDriver, IRP_MJ_SET_SECURITY), STATUS_SUCCESS);
    return TRUE;
}

START_TEST(KsHandlers)
{
    if (!HeaderStart())
        return;
    TestHandlers();
    IoDeleteDevice(HeaderDevice);
}

START_TEST(KsCreateItems)
{
    if (!HeaderStart())
        return;
    TestCreateItems();
    IoDeleteDevice(HeaderDevice);
}

START_TEST(KsObjectHeader)
{
    if (!HeaderStart())
        return;
    TestObjects();
    IoDeleteDevice(HeaderDevice);
}

START_TEST(KsStackDepth)
{
    if (!HeaderStart())
        return;
    TestStackDepth();
    IoDeleteDevice(HeaderDevice);
}

START_TEST(KsDefaults)
{
    if (!HeaderStart())
        return;
    TestDefaults();
    IoDeleteDevice(HeaderDevice);
}
