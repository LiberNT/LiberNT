/*
 * PROJECT:     LiberNT Kernel-Mode Tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Lists that a property returns, and handlers with memory of the driver
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "KsTest.h"

static const GUID TestSet = { 0x66666666 };
static const ULONG Items[] = { 5, 6, 7 };

static
NTSTATUS
NTAPI
GetList(
    _In_ PIRP Irp,
    _In_ PKSIDENTIFIER Request,
    _Inout_ PVOID Data)
{
    UNREFERENCED_PARAMETER(Request);
    UNREFERENCED_PARAMETER(Data);
    return KsHandleSizedListQuery(Irp, RTL_NUMBER_OF(Items), sizeof(Items[0]), Items);
}

static const KSPROPERTY_ITEM ListItems[] = { { 0, { GetList }, sizeof(KSPROPERTY), 0, { NULL }, NULL, 0, NULL, NULL, 0 } };
static const KSPROPERTY_SET ListSets[] = { { &TestSet, RTL_NUMBER_OF(ListItems), ListItems, 0, NULL } };

static
NTSTATUS
ListHandler(
    _In_ PIRP Irp)
{
    return KsPropertyHandler(Irp, RTL_NUMBER_OF(ListSets), ListSets);
}

START_TEST(KsListQuery)
{
    static const struct
    {
        ULONG Length;
        NTSTATUS Status;
        ULONG Information;
    } Cases[] =
    {
        { 0, STATUS_BUFFER_OVERFLOW, 20 },
        { 3, STATUS_BUFFER_TOO_SMALL, 0 },
        { 4, STATUS_SUCCESS, 4 },
        { 8, STATUS_SUCCESS, 8 },
        { 12, STATUS_BUFFER_TOO_SMALL, 0 },
        { 20, STATUS_SUCCESS, 20 },
        { 24, STATUS_SUCCESS, 20 }
    };
    ULONG Buffer[6], i;
    ULONG_PTR Information;
    KSPROPERTY Property;
    NTSTATUS Status;

    Property.Set = TestSet;
    Property.Id = 0;
    Property.Flags = KSPROPERTY_TYPE_GET;
    for (i = 0; i < RTL_NUMBER_OF(Cases); i++)
    {
        RtlZeroMemory(Buffer, sizeof(Buffer));
        Status = KstIoControl(ListHandler, IOCTL_KS_PROPERTY, &Property, sizeof(Property), Cases[i].Length != 0 ? Buffer : NULL, Cases[i].Length, &Information);
        ok(Status == Cases[i].Status, "Length %lu: 0x%lx, expected 0x%lx\n", Cases[i].Length, Status, Cases[i].Status);
        ok(Information == Cases[i].Information, "Length %lu: %lu bytes, expected %lu\n", Cases[i].Length, (ULONG)Information, Cases[i].Information);
        if (NT_SUCCESS(Status) && Cases[i].Length >= sizeof(ULONG))
            ok(Buffer[0] == 20, "Length %lu: size %lu\n", Cases[i].Length, Buffer[0]);
        if (NT_SUCCESS(Status) && Cases[i].Length >= 8)
            ok(Buffer[1] == 3, "Length %lu: count %lu\n", Cases[i].Length, Buffer[1]);
        if (NT_SUCCESS(Status) && Cases[i].Length >= 20)
            ok(Buffer[2] == 5 && Buffer[4] == 7, "Length %lu: items %lu, %lu\n", Cases[i].Length, Buffer[2], Buffer[4]);
    }
}

typedef struct _BIG_ITEM
{
    KSPROPERTY_ITEM Item;
    ULONG Own;
} BIG_ITEM;

static ULONG AllocatorCalls, AllocatorSize, AllocatorInput, SeenOwn;

static
NTSTATUS
NTAPI
OwnAllocator(
    _In_ PIRP Irp,
    _In_ ULONG BufferSize,
    _In_ BOOLEAN InputOperation)
{
    AllocatorCalls++;
    AllocatorSize = BufferSize;
    AllocatorInput = InputOperation;
    Irp->AssociatedIrp.SystemBuffer = ExAllocatePoolWithTag(NonPagedPoolNx, BufferSize, 'usKK');
    if (Irp->AssociatedIrp.SystemBuffer == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    Irp->Flags |= IRP_BUFFERED_IO | IRP_DEALLOCATE_BUFFER;
    return STATUS_SUCCESS;
}

static
NTSTATUS
NTAPI
GetValue(
    _In_ PIRP Irp,
    _In_ PKSIDENTIFIER Request,
    _Inout_ PVOID Data)
{
    UNREFERENCED_PARAMETER(Request);
    SeenOwn = CONTAINING_RECORD(KSPROPERTY_ITEM_IRP_STORAGE(Irp), BIG_ITEM, Item)->Own;
    *(PULONG)Data = 11;
    return STATUS_SUCCESS;
}

static const BIG_ITEM BigItems[] =
{
    { { 0, { GetValue }, sizeof(KSPROPERTY), sizeof(ULONG), { NULL }, NULL, 0, NULL, NULL, 0 }, 100 },
    { { 1, { GetValue }, sizeof(KSPROPERTY), sizeof(ULONG), { NULL }, NULL, 0, NULL, NULL, 0 }, 101 }
};
static const KSPROPERTY_SET BigSets[] = { { &TestSet, RTL_NUMBER_OF(BigItems), &BigItems[0].Item, 0, NULL } };

static
NTSTATUS
BigHandler(
    _In_ PIRP Irp)
{
    return KsPropertyHandlerWithAllocator(Irp, RTL_NUMBER_OF(BigSets), BigSets, OwnAllocator, sizeof(BIG_ITEM));
}

/* Items of a larger size carry data of the driver, and its allocator makes the buffer */
START_TEST(KsOwnItems)
{
    KSPROPERTY Property;
    ULONG_PTR Information;
    ULONG Value = 0;
    NTSTATUS Status;

    AllocatorCalls = SeenOwn = 0;
    Property.Set = TestSet;
    Property.Id = 1;
    Property.Flags = KSPROPERTY_TYPE_GET;
    Status = KstIoControl(BigHandler, IOCTL_KS_PROPERTY, &Property, sizeof(Property), &Value, sizeof(Value), &Information);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok_eq_ulong(SeenOwn, 101UL);
    ok_eq_ulongptr(Information, sizeof(Value));
    trace("The allocator was called %lu times for %lu bytes, input %lu\n", AllocatorCalls, AllocatorSize, AllocatorInput);
}

/* ---- How many bytes a request returns when its handler does not say so ---- */

static NTSTATUS QuietStatus;

static
NTSTATUS
NTAPI
Quiet(
    _In_ PIRP Irp,
    _In_ PKSIDENTIFIER Request,
    _Inout_ PVOID Data)
{
    UNREFERENCED_PARAMETER(Irp);
    UNREFERENCED_PARAMETER(Request);
    UNREFERENCED_PARAMETER(Data);
    return QuietStatus;
}

static const KSPROPERTY_ITEM QuietItems[] = { { 0, { Quiet }, sizeof(KSPROPERTY), 4, { Quiet }, NULL, 0, NULL, NULL, 0 } };
static const KSPROPERTY_SET QuietSets[] = { { &TestSet, RTL_NUMBER_OF(QuietItems), QuietItems, 0, NULL } };
static const KSMETHOD_ITEM QuietMethods[] =
{
    { 0, { Quiet }, sizeof(KSMETHOD), 4, NULL, KSMETHOD_TYPE_READ },
    { 1, { Quiet }, sizeof(KSMETHOD), 4, NULL, KSMETHOD_TYPE_WRITE },
    { 2, { Quiet }, sizeof(KSMETHOD), 4, NULL, KSMETHOD_TYPE_MODIFY },
    { 3, { Quiet }, sizeof(KSMETHOD), 0, NULL, KSMETHOD_TYPE_NONE }
};
static const KSMETHOD_SET QuietMethodSets[] = { { &TestSet, RTL_NUMBER_OF(QuietMethods), QuietMethods, 0, NULL } };

static NTSTATUS QuietProperty(_In_ PIRP Irp) { return KsPropertyHandler(Irp, RTL_NUMBER_OF(QuietSets), QuietSets); }
static NTSTATUS QuietMethod(_In_ PIRP Irp) { return KsMethodHandler(Irp, RTL_NUMBER_OF(QuietMethodSets), QuietMethodSets); }

static
VOID
AskQuiet(
    _In_ KST_HANDLER *Handler,
    _In_ ULONG ControlCode,
    _In_ ULONG Id,
    _In_ ULONG Flags,
    _In_ NTSTATUS Status,
    _In_ ULONG Length,
    _In_ ULONG Expected)
{
    KSPROPERTY Request;
    ULONG_PTR Information;
    ULONG Buffer[4] = { 0 };
    NTSTATUS Result;

    QuietStatus = Status;
    Request.Set = TestSet;
    Request.Id = Id;
    Request.Flags = Flags;
    Result = KstIoControl(Handler, ControlCode, &Request, sizeof(Request), Buffer, Length, &Information);
    ok(Result == Status, "Id %lu, flags %lu, %lu bytes: 0x%lx, expected 0x%lx\n", Id, Flags, Length, Result, Status);
    ok(Information == Expected, "Id %lu, flags %lu, %lu bytes, status 0x%lx: returns %lu, expected %lu\n", Id, Flags, Length, Status, (ULONG)Information, Expected);
}

START_TEST(KsQuietHandlers)
{
    AskQuiet(QuietProperty, IOCTL_KS_PROPERTY, 0, KSPROPERTY_TYPE_GET, STATUS_SUCCESS, 4, 4);
    AskQuiet(QuietProperty, IOCTL_KS_PROPERTY, 0, KSPROPERTY_TYPE_GET, STATUS_SUCCESS, 12, 4);
    AskQuiet(QuietProperty, IOCTL_KS_PROPERTY, 0, KSPROPERTY_TYPE_GET, STATUS_BUFFER_OVERFLOW, 8, 4);
    AskQuiet(QuietProperty, IOCTL_KS_PROPERTY, 0, KSPROPERTY_TYPE_GET, STATUS_DEVICE_BUSY, 8, 4);
    AskQuiet(QuietProperty, IOCTL_KS_PROPERTY, 0, KSPROPERTY_TYPE_SET, STATUS_SUCCESS, 8, 0);
    AskQuiet(QuietMethod, IOCTL_KS_METHOD, 0, KSMETHOD_TYPE_SEND, STATUS_SUCCESS, 8, 0);
    AskQuiet(QuietMethod, IOCTL_KS_METHOD, 1, KSMETHOD_TYPE_SEND, STATUS_SUCCESS, 8, 0);
    AskQuiet(QuietMethod, IOCTL_KS_METHOD, 2, KSMETHOD_TYPE_SEND, STATUS_SUCCESS, 8, 0);
    AskQuiet(QuietMethod, IOCTL_KS_METHOD, 3, KSMETHOD_TYPE_SEND, STATUS_SUCCESS, 8, 0);
    AskQuiet(QuietMethod, IOCTL_KS_METHOD, 3, KSMETHOD_TYPE_SEND, STATUS_SUCCESS, 0, 0);
}
