/*
 * PROJECT:     LiberNT Kernel-Mode Tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Contract of the property handlers of ks.sys
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <kmt_test.h>
#include <ks.h>

#define PROPERTY_VALUE 0x12345678UL

static const GUID PropertySetId = { 0x5f3c8b1a, 0x7d42, 0x4e19, { 0x9a, 0x60, 0x1c, 0x2d, 0x3e, 0x4f, 0x50, 0x61 } };
static const GUID OtherSetId = { 0x5f3c8b1b, 0x7d42, 0x4e19, { 0x9a, 0x60, 0x1c, 0x2d, 0x3e, 0x4f, 0x50, 0x61 } };

typedef struct _PROPERTY_CALL
{
    ULONG Gets;
    ULONG Sets;
    ULONG Id;
    ULONG Value;
    BOOLEAN Aligned;
    BOOLEAN Copied;
    const KSPROPERTY_SET *Set;
} PROPERTY_CALL;

static const GUID NoSetId;
static PROPERTY_CALL PropertyCall;
static PVOID PropertyCallerInput;

static
VOID
PropertyRecord(
    _In_ PIRP Irp,
    _In_ PKSIDENTIFIER Request,
    _In_ PVOID Data)
{
    PropertyCall.Id = Request->Id;
    PropertyCall.Aligned = (((ULONG_PTR)Request | (ULONG_PTR)Data) & FILE_QUAD_ALIGNMENT) == 0;
    PropertyCall.Copied = (PVOID)Request != PropertyCallerInput;
    PropertyCall.Set = KSPROPERTY_SET_IRP_STORAGE(Irp);
}

static
NTSTATUS
NTAPI
PropertyGet(
    _In_ PIRP Irp,
    _In_ PKSIDENTIFIER Request,
    _Inout_ PVOID Data)
{
    PropertyCall.Gets++;
    PropertyRecord(Irp, Request, Data);
    *(PULONG)Data = PROPERTY_VALUE;
    Irp->IoStatus.Information = sizeof(ULONG);
    return STATUS_SUCCESS;
}

static
NTSTATUS
NTAPI
PropertySet(
    _In_ PIRP Irp,
    _In_ PKSIDENTIFIER Request,
    _Inout_ PVOID Data)
{
    PropertyCall.Sets++;
    PropertyRecord(Irp, Request, Data);
    PropertyCall.Value = *(PULONG)Data;
    return STATUS_SUCCESS;
}

static const KSPROPERTY PropertyRelations[2] =
{
    { .Set = { 0x5f3c8b1a, 0x7d42, 0x4e19, { 0x9a, 0x60, 0x1c, 0x2d, 0x3e, 0x4f, 0x50, 0x61 } }, .Id = 2 },
    { .Set = { 0x5f3c8b1a, 0x7d42, 0x4e19, { 0x9a, 0x60, 0x1c, 0x2d, 0x3e, 0x4f, 0x50, 0x61 } }, .Id = 3 },
};

static const KSPROPERTY_ITEM PropertyItems[] =
{
    { 1, { PropertyGet }, sizeof(KSPROPERTY), sizeof(ULONG), { PropertySet }, NULL, RTL_NUMBER_OF(PropertyRelations), PropertyRelations, NULL, sizeof(ULONG) },
    { 2, { PropertyGet }, sizeof(KSPROPERTY) + 8, sizeof(ULONG), { NULL }, NULL, 0, NULL, NULL, 0 },
};

static const KSPROPERTY_SET PropertySets[] =
{
    { &PropertySetId, RTL_NUMBER_OF(PropertyItems), PropertyItems, 0, NULL },
};

static
NTSTATUS
PropertyRequest(
    _In_ const GUID *Set,
    _In_ ULONG Id,
    _In_ ULONG Flags,
    _In_ ULONG InputLength,
    _Inout_opt_ PVOID Data,
    _In_ ULONG DataLength,
    _Out_ PULONG_PTR Information)
{
    UCHAR Input[sizeof(KSPROPERTY) + 8];
    PKSPROPERTY Property = (PKSPROPERTY)Input;
    PIO_STACK_LOCATION IoStack;
    NTSTATUS Status;
    PIRP Irp;

    *Information = MAXULONG_PTR;
    RtlZeroMemory(Input, sizeof(Input));
    Property->Set = *Set;
    Property->Id = Id;
    Property->Flags = Flags;
    PropertyCallerInput = Input;
    RtlZeroMemory(&PropertyCall, sizeof(PropertyCall));

    Irp = IoAllocateIrp(1, FALSE);
    if (Irp == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    IoSetNextIrpStackLocation(Irp);
    IoStack = IoGetCurrentIrpStackLocation(Irp);
    IoStack->MajorFunction = IRP_MJ_DEVICE_CONTROL;
    IoStack->Parameters.DeviceIoControl.IoControlCode = IOCTL_KS_PROPERTY;
    IoStack->Parameters.DeviceIoControl.Type3InputBuffer = Input;
    IoStack->Parameters.DeviceIoControl.InputBufferLength = InputLength;
    IoStack->Parameters.DeviceIoControl.OutputBufferLength = DataLength;
    Irp->RequestorMode = KernelMode;
    Irp->UserBuffer = Data;
    Irp->IoStatus.Status = STATUS_NOT_SUPPORTED;

    Status = KsPropertyHandler(Irp, RTL_NUMBER_OF(PropertySets), PropertySets);

    /* The handler leaves the status and the completion to its caller */
    ok_eq_hex(Irp->IoStatus.Status, STATUS_NOT_SUPPORTED);
    *Information = Irp->IoStatus.Information;
    if (Irp->AssociatedIrp.SystemBuffer != NULL)
    {
        if (Data != NULL && !NT_ERROR(Status) && *Information != 0 && *Information <= DataLength)
            RtlCopyMemory(Data, Irp->AssociatedIrp.SystemBuffer, *Information);
        ExFreePool(Irp->AssociatedIrp.SystemBuffer);
    }
    IoFreeIrp(Irp);
    return Status;
}

static
VOID
TestGetSet(VOID)
{
    ULONG_PTR Information;
    NTSTATUS Status;
    ULONG Value;

    Value = 0;
    Status = PropertyRequest(&PropertySetId, 1, KSPROPERTY_TYPE_GET, sizeof(KSPROPERTY), &Value, sizeof(Value), &Information);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok_eq_ulongptr(Information, sizeof(ULONG));
    ok_eq_hex(Value, PROPERTY_VALUE);
    ok_eq_ulong(PropertyCall.Gets, 1UL);
    ok_eq_ulong(PropertyCall.Id, 1UL);
    ok_bool_true(PropertyCall.Aligned, "Aligned");
    ok_bool_true(PropertyCall.Copied, "Copied");
    ok_eq_pointer(PropertyCall.Set, &PropertySets[0]);

    Value = 0xCAFE;
    Status = PropertyRequest(&PropertySetId, 1, KSPROPERTY_TYPE_SET, sizeof(KSPROPERTY), &Value, sizeof(Value), &Information);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok_eq_ulongptr(Information, 0);
    ok_eq_ulong(PropertyCall.Sets, 1UL);
    ok_eq_hex(PropertyCall.Value, 0xCAFEUL);

    /* Neither the set, the item nor the direction exists */
    Status = PropertyRequest(&OtherSetId, 1, KSPROPERTY_TYPE_GET, sizeof(KSPROPERTY), &Value, sizeof(Value), &Information);
    ok_eq_hex(Status, STATUS_PROPSET_NOT_FOUND);
    ok_eq_ulongptr(Information, 0);
    Status = PropertyRequest(&PropertySetId, 9, KSPROPERTY_TYPE_GET, sizeof(KSPROPERTY), &Value, sizeof(Value), &Information);
    ok_eq_hex(Status, STATUS_NOT_FOUND);
    Status = PropertyRequest(&PropertySetId, 2, KSPROPERTY_TYPE_SET, sizeof(KSPROPERTY) + 8, &Value, sizeof(Value), &Information);
    ok_eq_hex(Status, STATUS_NOT_FOUND);

    /* Short buffers */
    Status = PropertyRequest(&PropertySetId, 1, KSPROPERTY_TYPE_GET, sizeof(KSPROPERTY) - 1, &Value, sizeof(Value), &Information);
    ok_eq_hex(Status, STATUS_INVALID_BUFFER_SIZE);
    Status = PropertyRequest(&PropertySetId, 2, KSPROPERTY_TYPE_GET, sizeof(KSPROPERTY), &Value, sizeof(Value), &Information);
    ok_eq_hex(Status, STATUS_BUFFER_TOO_SMALL);
    Status = PropertyRequest(&PropertySetId, 1, KSPROPERTY_TYPE_GET, sizeof(KSPROPERTY), NULL, 0, &Information);
    ok_eq_hex(Status, STATUS_BUFFER_TOO_SMALL);
    ok_eq_ulongptr(Information, 0);
    Status = PropertyRequest(&PropertySetId, 1, KSPROPERTY_TYPE_GET, sizeof(KSPROPERTY), &Value, sizeof(Value) - 1, &Information);
    ok_eq_hex(Status, STATUS_BUFFER_TOO_SMALL);
    ok_eq_ulongptr(Information, 0);
    ok_eq_ulong(PropertyCall.Gets, 0UL);
}

static
VOID
TestSupport(VOID)
{
    struct
    {
        KSMULTIPLE_ITEM Header;
        KSIDENTIFIER Items[RTL_NUMBER_OF(PropertyRelations)];
    } Relations;
    KSPROPERTY_DESCRIPTION Description;
    ULONG_PTR Information;
    NTSTATUS Status;
    ULONG Access, Size;

    Status = PropertyRequest(&PropertySetId, 0, KSPROPERTY_TYPE_SETSUPPORT, sizeof(KSPROPERTY), NULL, 0, &Information);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok_eq_ulongptr(Information, 0);
    Status = PropertyRequest(&OtherSetId, 0, KSPROPERTY_TYPE_SETSUPPORT, sizeof(KSPROPERTY), NULL, 0, &Information);
    ok_eq_hex(Status, STATUS_PROPSET_NOT_FOUND);

    Access = 0;
    Status = PropertyRequest(&PropertySetId, 1, KSPROPERTY_TYPE_BASICSUPPORT, sizeof(KSPROPERTY), &Access, sizeof(Access), &Information);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok_eq_ulongptr(Information, sizeof(ULONG));
    ok_eq_hex(Access, (ULONG)(KSPROPERTY_TYPE_GET | KSPROPERTY_TYPE_SET));
    Status = PropertyRequest(&PropertySetId, 2, KSPROPERTY_TYPE_BASICSUPPORT, sizeof(KSPROPERTY), &Access, sizeof(Access), &Information);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok_eq_hex(Access, (ULONG)KSPROPERTY_TYPE_GET);

    RtlFillMemory(&Description, sizeof(Description), 0x55);
    Status = PropertyRequest(&PropertySetId, 1, KSPROPERTY_TYPE_BASICSUPPORT, sizeof(KSPROPERTY), &Description, sizeof(Description), &Information);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok_eq_ulongptr(Information, sizeof(Description));
    ok_eq_hex(Description.AccessFlags, (ULONG)(KSPROPERTY_TYPE_GET | KSPROPERTY_TYPE_SET));
    ok_eq_ulong(Description.DescriptionSize, (ULONG)sizeof(Description));
    ok_eq_ulong(Description.MembersListCount, 0UL);
    ok_eq_ulong(Description.Reserved, 0UL);
    ok_bool_true(IsEqualGUID(&Description.PropTypeSet.Set, &NoSetId), "No value type");

    Status = PropertyRequest(&PropertySetId, 1, KSPROPERTY_TYPE_RELATIONS, sizeof(KSPROPERTY), NULL, 0, &Information);
    ok_eq_hex(Status, STATUS_BUFFER_OVERFLOW);
    ok_eq_ulongptr(Information, sizeof(Relations));
    RtlZeroMemory(&Relations, sizeof(Relations));
    Status = PropertyRequest(&PropertySetId, 1, KSPROPERTY_TYPE_RELATIONS, sizeof(KSPROPERTY), &Relations.Header, sizeof(Relations.Header), &Information);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok_eq_ulong(Relations.Header.Size, (ULONG)sizeof(Relations));
    ok_eq_ulong(Relations.Header.Count, 2UL);
    Status = PropertyRequest(&PropertySetId, 1, KSPROPERTY_TYPE_RELATIONS, sizeof(KSPROPERTY), &Relations, sizeof(Relations), &Information);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok_eq_ulongptr(Information, sizeof(Relations));
    ok_eq_ulong(Relations.Items[0].Id, 2UL);
    ok_eq_ulong(Relations.Items[1].Id, 3UL);

    Size = 0;
    Status = PropertyRequest(&PropertySetId, 1, KSPROPERTY_TYPE_SERIALIZESIZE, sizeof(KSPROPERTY), &Size, sizeof(Size), &Information);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok_eq_ulong(Size, (ULONG)sizeof(ULONG));
    ok_eq_ulong(PropertyCall.Gets + PropertyCall.Sets, 0UL);
}

START_TEST(KsProperty)
{
    TestGetSet();
    TestSupport();
}
