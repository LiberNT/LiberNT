/*
 * PROJECT:     LiberNT Kernel-Mode Tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Contract of the method handlers of ks.sys
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <kmt_test.h>
#include <ks.h>

static const GUID MethodSetId = { 0x6a0d4c2b, 0x8e53, 0x4f2a, { 0x8b, 0x71, 0x2d, 0x3e, 0x4f, 0x50, 0x61, 0x72 } };
static const GUID OtherSetId = { 0x6a0d4c2c, 0x8e53, 0x4f2a, { 0x8b, 0x71, 0x2d, 0x3e, 0x4f, 0x50, 0x61, 0x72 } };

static ULONG MethodCalls;
static ULONG MethodSeen;
static const KSMETHOD_SET *MethodSet;
static const KSMETHOD_ITEM *MethodItem;

static
NTSTATUS
NTAPI
MethodHandler(
    _In_ PIRP Irp,
    _In_ PKSIDENTIFIER Request,
    _Inout_ PVOID Data)
{
    MethodCalls++;
    MethodSeen = *(PULONG)Data;
    MethodSet = KSMETHOD_SET_IRP_STORAGE(Irp);
    MethodItem = KSMETHOD_ITEM_IRP_STORAGE(Irp);
    *(PULONG)Data = 0x1000 + Request->Id;
    Irp->IoStatus.Information = sizeof(ULONG);
    return STATUS_SUCCESS;
}

static const KSMETHOD_ITEM MethodItems[] =
{
    { 1, { MethodHandler }, sizeof(KSMETHOD), sizeof(ULONG), NULL, KSMETHOD_TYPE_READ },
    { 2, { MethodHandler }, sizeof(KSMETHOD), sizeof(ULONG), NULL, KSMETHOD_TYPE_WRITE },
    { 3, { MethodHandler }, sizeof(KSMETHOD), sizeof(ULONG), NULL, KSMETHOD_TYPE_MODIFY },
    { 4, { MethodHandler }, sizeof(KSMETHOD), sizeof(ULONG), NULL, KSMETHOD_TYPE_MODIFY | KSMETHOD_TYPE_SOURCE },
};

static const KSMETHOD_SET MethodSets[] =
{
    { &MethodSetId, RTL_NUMBER_OF(MethodItems), MethodItems, 0, NULL },
};

static
NTSTATUS
MethodRequest(
    _In_ const GUID *Set,
    _In_ ULONG Id,
    _In_ ULONG Flags,
    _In_ ULONG InputLength,
    _Inout_ PULONG Data,
    _In_ ULONG DataLength,
    _Out_ PULONG_PTR Information)
{
    PIO_STACK_LOCATION IoStack;
    KSMETHOD Method;
    NTSTATUS Status;
    PIRP Irp;

    *Information = MAXULONG_PTR;
    RtlZeroMemory(&Method, sizeof(Method));
    Method.Set = *Set;
    Method.Id = Id;
    Method.Flags = Flags;
    MethodCalls = 0;
    MethodSeen = 0;

    Irp = IoAllocateIrp(1, FALSE);
    if (Irp == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    IoSetNextIrpStackLocation(Irp);
    IoStack = IoGetCurrentIrpStackLocation(Irp);
    IoStack->MajorFunction = IRP_MJ_DEVICE_CONTROL;
    IoStack->Parameters.DeviceIoControl.IoControlCode = IOCTL_KS_METHOD;
    IoStack->Parameters.DeviceIoControl.Type3InputBuffer = &Method;
    IoStack->Parameters.DeviceIoControl.InputBufferLength = InputLength;
    IoStack->Parameters.DeviceIoControl.OutputBufferLength = DataLength;
    Irp->RequestorMode = KernelMode;
    Irp->UserBuffer = Data;
    Irp->IoStatus.Status = STATUS_NOT_SUPPORTED;

    Status = KsMethodHandler(Irp, RTL_NUMBER_OF(MethodSets), MethodSets);
    ok_eq_hex(Irp->IoStatus.Status, STATUS_NOT_SUPPORTED);
    *Information = Irp->IoStatus.Information;

    if (Irp->MdlAddress != NULL)
    {
        MmUnlockPages(Irp->MdlAddress);
        IoFreeMdl(Irp->MdlAddress);
    }
    else if (Irp->AssociatedIrp.SystemBuffer != NULL && (Irp->Flags & IRP_INPUT_OPERATION) != 0 &&
             !NT_ERROR(Status) && *Information <= DataLength)
    {
        RtlCopyMemory(Data, Irp->AssociatedIrp.SystemBuffer, *Information);
    }
    if (Irp->AssociatedIrp.SystemBuffer != NULL)
        ExFreePool(Irp->AssociatedIrp.SystemBuffer);
    IoFreeIrp(Irp);
    return Status;
}

START_TEST(KsMethod)
{
    ULONG_PTR Information;
    NTSTATUS Status;
    ULONG Value;

    /* The flags of the item say which way the data goes */
    Value = 0xAAAA;
    Status = MethodRequest(&MethodSetId, 1, KSMETHOD_TYPE_SEND, sizeof(KSMETHOD), &Value, sizeof(Value), &Information);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok_eq_ulong(MethodCalls, 1UL);
    ok_eq_hex(MethodSeen, 0xAAAAUL);
    ok_eq_hex(Value, 0xAAAAUL);
    ok_eq_pointer(MethodSet, &MethodSets[0]);
    ok_eq_pointer(MethodItem, NULL);

    Value = 0xBBBB;
    Status = MethodRequest(&MethodSetId, 2, KSMETHOD_TYPE_SEND, sizeof(KSMETHOD), &Value, sizeof(Value), &Information);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok_eq_ulongptr(Information, sizeof(ULONG));
    ok_eq_hex(Value, 0x1002UL);

    Value = 0xCCCC;
    Status = MethodRequest(&MethodSetId, 3, KSMETHOD_TYPE_SEND, sizeof(KSMETHOD), &Value, sizeof(Value), &Information);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok_eq_hex(MethodSeen, 0xCCCCUL);
    ok_eq_hex(Value, 0x1003UL);

    /* A source method works on the caller's own pages */
    Value = 0xDDDD;
    Status = MethodRequest(&MethodSetId, 4, KSMETHOD_TYPE_SEND, sizeof(KSMETHOD), &Value, sizeof(Value), &Information);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok_eq_hex(MethodSeen, 0xDDDDUL);
    ok_eq_hex(Value, 0x1004UL);

    Status = MethodRequest(&OtherSetId, 1, KSMETHOD_TYPE_SEND, sizeof(KSMETHOD), &Value, sizeof(Value), &Information);
    ok_eq_hex(Status, STATUS_PROPSET_NOT_FOUND);
    ok_eq_ulongptr(Information, 0);
    Status = MethodRequest(&MethodSetId, 9, KSMETHOD_TYPE_SEND, sizeof(KSMETHOD), &Value, sizeof(Value), &Information);
    ok_eq_hex(Status, STATUS_NOT_FOUND);
    Status = MethodRequest(&MethodSetId, 1, KSMETHOD_TYPE_SEND, sizeof(KSMETHOD) - 1, &Value, sizeof(Value), &Information);
    ok_eq_hex(Status, STATUS_INVALID_BUFFER_SIZE);
    Status = MethodRequest(&MethodSetId, 2, KSMETHOD_TYPE_SEND, sizeof(KSMETHOD), &Value, sizeof(Value) - 1, &Information);
    ok_eq_hex(Status, STATUS_BUFFER_TOO_SMALL);
    Status = MethodRequest(&MethodSetId, 2, KSMETHOD_TYPE_SEND, sizeof(KSMETHOD), &Value, 0, &Information);
    ok_eq_hex(Status, STATUS_BUFFER_TOO_SMALL);
    ok_eq_ulongptr(Information, 0);
    ok_eq_ulong(MethodCalls, 0UL);

    Status = MethodRequest(&MethodSetId, 0, KSMETHOD_TYPE_SETSUPPORT, sizeof(KSMETHOD), &Value, 0, &Information);
    ok_eq_hex(Status, STATUS_SUCCESS);
    Status = MethodRequest(&OtherSetId, 0, KSMETHOD_TYPE_SETSUPPORT, sizeof(KSMETHOD), &Value, 0, &Information);
    ok_eq_hex(Status, STATUS_PROPSET_NOT_FOUND);
    Status = MethodRequest(&MethodSetId, 3, KSMETHOD_TYPE_BASICSUPPORT, sizeof(KSMETHOD), &Value, 0, &Information);
    ok_eq_hex(Status, STATUS_BUFFER_TOO_SMALL);
    Value = 0;
    Status = MethodRequest(&MethodSetId, 3, KSMETHOD_TYPE_BASICSUPPORT, sizeof(KSMETHOD), &Value, sizeof(Value), &Information);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok_eq_ulongptr(Information, sizeof(ULONG));
    ok_eq_hex(Value, (ULONG)KSMETHOD_TYPE_MODIFY);
    ok_eq_ulong(MethodCalls, 0UL);
}
