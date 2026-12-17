/*
 * PROJECT:     LiberNT Kernel-Mode Tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     AVStream devices, filter factories and filters
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "KsAv.h"

static const KSPIN_INTERFACE StandardInterface = DEFINE_KSPIN_INTERFACE_ITEM(KSINTERFACESETID_Standard, KSINTERFACE_STANDARD_STREAMING);
static const KSPIN_MEDIUM StandardMedium = DEFINE_KSPIN_MEDIUM_ITEM(KSMEDIUMSETID_Standard, KSMEDIUM_TYPE_ANYINSTANCE);

static const KSPIN_DESCRIPTOR_EX Pins[] =
{
    {
        &KavPinDispatch, NULL,
        { 1, &StandardInterface, 1, &StandardMedium, RTL_NUMBER_OF(KavRanges), KavRanges, KSPIN_DATAFLOW_IN, KSPIN_COMMUNICATION_SINK, &KavSub, NULL, { 0 } },
        0, 2, 1, NULL, NULL
    },
    {
        &KavPinDispatch, NULL,
        { 1, &StandardInterface, 1, &StandardMedium, RTL_NUMBER_OF(KavRanges), KavRanges, KSPIN_DATAFLOW_OUT, KSPIN_COMMUNICATION_SINK, NULL, NULL, { 0 } },
        0, 1, 0, NULL, NULL
    }
};

static const KSFILTER_DESCRIPTOR Filter =
{
    &KavPlainFilter, NULL, KSFILTER_DESCRIPTOR_VERSION, 0, &KavReference, RTL_NUMBER_OF(Pins), sizeof(Pins[0]), Pins,
    0, NULL, 0, sizeof(KSNODE_DESCRIPTOR), NULL, 0, NULL, NULL
};
static const KSFILTER_DESCRIPTOR *const Filters[] = { &Filter };

static BOOLEAN FactoryAtAdd;

static
VOID
CheckAdd(
    _In_ PKSDEVICE Device)
{
    FactoryAtAdd = KsGetFirstChild(Device) != NULL;
    ok_eq_pointer(Device->Context, NULL);
    ok_bool_false(Device->Started, "Started in the add routine");
    ok(Device->Bag != NULL, "No bag\n");
    ok_eq_pointer(Device->PhysicalDeviceObject, Kav.Pdo);
    ok_eq_pointer(Device->NextDeviceObject, Kav.LowerDevice);
    ok_eq_pointer(KsGetDeviceForDeviceObject(Device->FunctionalDeviceObject), Device);
    Device->Context = &FactoryAtAdd;
}

static
VOID
CheckFactory(VOID)
{
    PKSFILTERFACTORY Factory;

    KsAcquireDevice(Kav.Device);
    Factory = KsGetFirstChild(Kav.Device);
    ok(Factory != NULL, "No filter factory\n");
    if (Factory != NULL)
    {
        ok_eq_pointer(Factory->FilterDescriptor, &Filter);
        ok_eq_pointer(KsGetParent(Factory), Kav.Device);
        ok_eq_pointer(KsGetDevice(Factory), Kav.Device);
        ok_eq_pointer(KsGetNextSibling(Factory), NULL);
        ok_eq_pointer(KsGetFirstChild(Factory), NULL);
        ok_eq_pointer(KsFilterFactoryGetSymbolicLink(Factory), NULL);
        ok(Factory->Bag != NULL && Factory->Bag != Kav.Device->Bag, "No bag of its own\n");
        ok_eq_pointer(Factory->Context, NULL);
    }
    KsReleaseDevice(Kav.Device);
}

START_TEST(KsAvDevice)
{
    static const GUID Unknown = { 0x12345678 };
    KAV_FILE File;

    KavOnAdd = CheckAdd;
    if (!KavCreate(RTL_NUMBER_OF(Filters), Filters))
    {
        KavDelete();
        return;
    }
    KavExpect({ KavAdd, 0 });
    ok_bool_true(FactoryAtAdd, "The factories are there when the add routine runs");
    ok_eq_pointer(Kav.Device->FunctionalDeviceObject, Kav.Top);
    ok_eq_hex(Kav.Top->DeviceType, (ULONG)FILE_DEVICE_KS);
    ok_eq_hex(Kav.Top->Characteristics & FILE_DEVICE_SECURE_OPEN, (ULONG)FILE_DEVICE_SECURE_OPEN);
    ok_eq_hex(Kav.Top->Flags & (DO_DEVICE_INITIALIZING | DO_POWER_PAGABLE), (ULONG)DO_POWER_PAGABLE);
    CheckFactory();

    ok_eq_hex(KavStartDevice(), STATUS_SUCCESS);
    ok_eq_hex(KavOpenFilter(&KavReference, &File), STATUS_SUCCESS);
    if (File.Object != NULL)
    {
        ok_bool_true(Kav.Device->Started, "Started after the start");
        ok_eq_pointer(KsGetObjectFromFileObject(File.Object), KavFilter);
        ok_eq_ulong(KsGetObjectTypeFromFileObject(File.Object), (ULONG)KsObjectTypeFilter);
        KavClose(&File);
    }
    KavExpect({ KavStart, 0 }, { KavPostStart, 0 }, { KavFilterCreate, 0 }, { KavFilterClose, 0 });
    ok_eq_hex(KavOpenFilter(&Unknown, &File), STATUS_OBJECT_NAME_NOT_FOUND);
    KavExpectNothing();

    ok_eq_hex(KavSendPnp(IRP_MN_QUERY_STOP_DEVICE), STATUS_SUCCESS);
    ok_eq_hex(KavSendPnp(IRP_MN_CANCEL_STOP_DEVICE), STATUS_SUCCESS);
    ok_eq_hex(KavSendPnp(IRP_MN_QUERY_REMOVE_DEVICE), STATUS_SUCCESS);
    ok_eq_hex(KavSendPnp(IRP_MN_CANCEL_REMOVE_DEVICE), STATUS_SUCCESS);
    KavExpect({ KavQueryStop, 0 }, { KavCancelStop, 0 }, { KavQueryRemove, 0 }, { KavCancelRemove, 0 });
    ok_eq_hex(KavSendPnp(IRP_MN_STOP_DEVICE), STATUS_SUCCESS);
    KavExpect({ KavStop, 0 });
    ok_bool_false(Kav.Device->Started, "Started after the stop");
    KavDelete();
    KavExpect({ KavRemove, 0 });
}

static
VOID
NTAPI
EarlyOpen(
    _In_ PVOID Context)
{
    KAV_FILE File;

    *(NTSTATUS *)Context = KavOpenFilter(&KavReference, &File);
    KavClose(&File);
    PsTerminateSystemThread(STATUS_SUCCESS);
}

/* An open that comes before the start waits for it */
START_TEST(KsAvEarlyOpen)
{
    LARGE_INTEGER Moment = { .QuadPart = -10000000LL };
    NTSTATUS Opened = STATUS_PENDING, Waited;
    PKTHREAD Thread;

    if (!KavCreate(RTL_NUMBER_OF(Filters), Filters))
    {
        KavDelete();
        return;
    }
    Thread = KmtStartThread(EarlyOpen, &Opened);
    Waited = KeWaitForSingleObject(Thread, Executive, KernelMode, FALSE, &Moment);
    ok_eq_hex(Waited, STATUS_TIMEOUT);
    ok_eq_hex(Opened, STATUS_PENDING);
    ok_eq_hex(KavStartDevice(), STATUS_SUCCESS);
    if (KeWaitForSingleObject(Thread, Executive, KernelMode, FALSE, &Moment) == STATUS_SUCCESS)
    {
        ok_eq_hex(Opened, STATUS_SUCCESS);
        KmtFinishThread(Thread, NULL);
    }
    else
    {
        ok(FALSE, "The open still waits after the start\n");
    }
    KavDelete();
}

static
VOID
CheckPinProperties(
    _In_ const KAV_FILE *File)
{
    KSPIN_CINSTANCES Instances;
    ULONG Value, Returned;

    ok_eq_hex(KavProperty(File, &KSPROPSETID_Pin, KSPROPERTY_PIN_CTYPES, KSPROPERTY_TYPE_GET, 0, &Value, sizeof(Value), &Returned), STATUS_SUCCESS);
    ok_eq_ulong(Value, 2UL);
    ok_eq_hex(KavProperty(File, &KSPROPSETID_Pin, KSPROPERTY_PIN_CINSTANCES, KSPROPERTY_TYPE_GET, 0, &Instances, sizeof(Instances), &Returned), STATUS_SUCCESS);
    ok_eq_ulong(Instances.PossibleCount, 2UL);
    ok_eq_ulong(Instances.CurrentCount, 0UL);
    ok_eq_hex(KavProperty(File, &KSPROPSETID_Pin, KSPROPERTY_PIN_NECESSARYINSTANCES, KSPROPERTY_TYPE_GET, 0, &Value, sizeof(Value), &Returned), STATUS_SUCCESS);
    ok_eq_ulong(Value, 1UL);
    ok_eq_hex(KavProperty(File, &KSPROPSETID_Pin, KSPROPERTY_PIN_CINSTANCES, KSPROPERTY_TYPE_GET, 2, &Instances, sizeof(Instances), &Returned), STATUS_INVALID_PARAMETER);
    ok_eq_hex(KavProperty(File, &KSPROPSETID_Pin, KSPROPERTY_PIN_GLOBALCINSTANCES, KSPROPERTY_TYPE_GET, 0, &Instances, sizeof(Instances), &Returned), STATUS_NOT_FOUND);
    ok_eq_hex(KavProperty(File, &KSPROPSETID_Pin, KSPROPERTY_PIN_CONSTRAINEDDATARANGES, KSPROPERTY_TYPE_GET, 0, NULL, 0, &Returned), STATUS_NOT_FOUND);
}

static
VOID
CheckTopology(
    _In_ const KAV_FILE *File)
{
    DECLSPEC_ALIGN(8) UCHAR Buffer[256];
    PKSMULTIPLE_ITEM List = (PKSMULTIPLE_ITEM)Buffer;
    KSCOMPONENTID Component;
    ULONG Returned;

    ok_eq_hex(KavProperty(File, &KSPROPSETID_Topology, KSPROPERTY_TOPOLOGY_CATEGORIES, KSPROPERTY_TYPE_GET, 0, Buffer, sizeof(Buffer), &Returned), STATUS_SUCCESS);
    ok_eq_ulong(List->Count, 0UL);
    ok_eq_hex(KavProperty(File, &KSPROPSETID_Topology, KSPROPERTY_TOPOLOGY_NODES, KSPROPERTY_TYPE_GET, 0, Buffer, sizeof(Buffer), &Returned), STATUS_SUCCESS);
    ok_eq_ulong(List->Count, 0UL);
    RtlZeroMemory(Buffer, sizeof(Buffer));
    ok_eq_hex(KavProperty(File, &KSPROPSETID_Topology, KSPROPERTY_TOPOLOGY_CONNECTIONS, KSPROPERTY_TYPE_GET, 0, Buffer, sizeof(Buffer), &Returned), STATUS_SUCCESS);
    ok_eq_ulong(List->Count, 0UL);
    ok_eq_hex(KavProperty(File, &KSPROPSETID_General, KSPROPERTY_GENERAL_COMPONENTID, KSPROPERTY_TYPE_GET, 0, &Component, sizeof(Component), &Returned), STATUS_NOT_FOUND);
    ok_eq_hex(KavProperty(File, &KavSub, 0, KSPROPERTY_TYPE_GET, 0, Buffer, sizeof(Buffer), &Returned), STATUS_PROPSET_NOT_FOUND);
    ok_eq_hex(KavProperty(File, &KavSub, 0, KSPROPERTY_TYPE_GET | KSPROPERTY_TYPE_TOPOLOGY, 0, Buffer, sizeof(Buffer), &Returned), STATUS_PROPSET_NOT_FOUND);
}

START_TEST(KsAvFilter)
{
    KAV_FILE File, Pin;

    if (!KavBegin(&Filter))
        return;
    ok_eq_hex(KavOpenFilter(&KavReference, &File), STATUS_SUCCESS);
    if (File.Object == NULL)
    {
        KavDelete();
        return;
    }
    ok_eq_pointer(KavFilter->Descriptor, &Filter);
    ok_eq_pointer(KsGetParent(KavFilter), KsGetFirstChild(Kav.Device));
    ok_eq_pointer(KsGetFirstChild(KsGetParent(KavFilter)), KavFilter);
    ok(KavFilter->Bag != NULL, "No bag\n");
    CheckPinProperties(&File);
    CheckTopology(&File);

    KsFilterAcquireControl(KavFilter);
    ok_eq_ulong(KsFilterGetChildPinCount(KavFilter, 0), 0UL);
    ok_eq_pointer(KsFilterGetFirstChildPin(KavFilter, 0), NULL);
    ok_eq_pointer(KsGetFirstChild(KavFilter), NULL);
    KsFilterReleaseControl(KavFilter);
    ok_eq_hex(KavConnect(&File, 1, NULL, &Pin), STATUS_SUCCESS);
    if (Pin.Object != NULL)
    {
        KsFilterAcquireControl(KavFilter);
        ok_eq_ulong(KsFilterGetChildPinCount(KavFilter, 1), 1UL);
        ok_eq_pointer(KsFilterGetFirstChildPin(KavFilter, 1), KavPins[0]);
        ok_eq_pointer(KsPinGetParentFilter(KavPins[0]), KavFilter);
        ok_eq_pointer(KsPinGetNextSiblingPin(KavPins[0]), NULL);
        KsFilterReleaseControl(KavFilter);
        KavClose(&Pin);
    }
    KavClose(&File);
    KavDelete();
}
