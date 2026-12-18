/*
 * PROJECT:     LiberNT ACPI Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Device Check, Bus Check and namespace deletion: expose the devices that appear at run time, remove those that leave
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#include <accommon.h>

#define NDEBUG
#include <debug.h>

static const ACPI_NAMESPACE_NODE AcpiDepartedNode;
ACPI_HANDLE const AcpiDepartedHandle = (ACPI_HANDLE)&AcpiDepartedNode;

static KMUTEX AcpiDeviceCheckLock;
static PFDO_DEVICE_DATA AcpiDeviceCheckFdo;
static PFDO_DEVICE_DATA AcpiDeviceCheckStarted;
static KSPIN_LOCK AcpiDepartedLock;
static LIST_ENTRY AcpiDepartedDevices;
static WORK_QUEUE_ITEM AcpiDepartureWorkItem;

typedef struct _ACPI_DEVICE_CHECK_WALK
{
    PFDO_DEVICE_DATA FdoData;
    ACPI_HANDLE Only;
    UINT32 AbsentLevel;
    BOOLEAN Changed;
} ACPI_DEVICE_CHECK_WALK, *PACPI_DEVICE_CHECK_WALK;

static
struct acpi_device *
AcpiDeviceCheckAncestor(
    _In_ ACPI_HANDLE Handle)
{
    struct acpi_device *Device;
    ACPI_HANDLE Parent;

    while (ACPI_SUCCESS(AcpiGetParent(Handle, &Parent)))
    {
        if (acpi_bus_get_device(Parent, &Device) == 0)
            return Device;
        Handle = Parent;
    }

    return NULL;
}

/* A device that comes back gets a new PDO: the missing one must no longer reach the device */
static
BOOLEAN
AcpiDeviceCheckMissing(
    _In_ PFDO_DEVICE_DATA FdoData,
    _In_ struct acpi_device *Device)
{
    PPDO_DEVICE_DATA PdoData = Device->pdo->DeviceExtension;
    BOOLEAN PciRoot = BuspIsPciRootDevice(PdoData);

    ASSERT(AcpiDeviceCheckLock.OwnerThread == KeGetCurrentThread());
    ASSERT(Device->handle != AcpiDepartedHandle);

    ExAcquireFastMutex(&FdoData->Mutex);
    ASSERT(!PdoData->Missing);
    ASSERT(PdoData->AcpiHandle == Device->handle);
    PdoData->Missing = TRUE;
    WritePointerRelease((PVOID *)&PdoData->AcpiHandle, AcpiDepartedHandle);
    ExReleaseFastMutex(&FdoData->Mutex);

    Device->pdo = NULL;
    AcpiWakeCancelDevice(Device->handle);
    return PciRoot;
}

static
ACPI_STATUS
AcpiDeviceCheckNode(
    _In_ ACPI_HANDLE Handle,
    _In_ UINT32 Level,
    _In_ void *Context,
    _In_opt_ void **ReturnValue)
{
    PACPI_DEVICE_CHECK_WALK Walk = Context;
    struct acpi_device *Device;
    struct acpi_device *Parent;

    UNREFERENCED_PARAMETER(ReturnValue);
    ASSERT(AcpiDeviceCheckLock.OwnerThread == KeGetCurrentThread());
    ASSERT(Level != 0);

    if (Level == 1 && Walk->Only != NULL && Handle != Walk->Only)
        return AE_CTRL_DEPTH;

    if (Level <= Walk->AbsentLevel)
        Walk->AbsentLevel = ACPI_UINT32_MAX;

    /* ACPI 6.5 section 6.3.7: the children of a device neither present nor functioning are not enumerated */
    if (Walk->AbsentLevel != ACPI_UINT32_MAX)
    {
        if (acpi_bus_get_device(Handle, &Device) == 0 && Device->pdo != NULL)
        {
            AcpiDeviceCheckMissing(Walk->FdoData, Device);
            Walk->Changed = TRUE;
        }
        return AE_OK;
    }

    if (acpi_bus_get_device(Handle, &Device) != 0)
    {
        Parent = AcpiDeviceCheckAncestor(Handle);
        if (Parent == NULL || acpi_bus_add(&Device, Parent, Handle, ACPI_BUS_TYPE_DEVICE) != 0)
        {
            DPRINT1("ACPI: device %p that appeared not added\n", Handle);
            return AE_CTRL_DEPTH;
        }
    }
    else if (acpi_bus_get_status(Device) != 0)
    {
        return AE_CTRL_DEPTH;
    }

    ASSERT(Device->handle == Handle);

    if (!Device->status.present)
    {
        BOOLEAN PciRoot = FALSE;

        if (Device->pdo != NULL)
        {
            PciRoot = AcpiDeviceCheckMissing(Walk->FdoData, Device);
            Walk->Changed = TRUE;
        }
        /* The PDOs of the devices under a PCI root are children of its PDO */
        if (!Device->status.functional || PciRoot)
            Walk->AbsentLevel = Level;
        return AE_OK;
    }

    if (Device->pdo == NULL && Bus_ShouldPlugInDevice(Device) &&
        NT_SUCCESS(Bus_PlugInDevice(Device, Walk->FdoData)) && Device->pdo != NULL)
    {
        Walk->Changed = TRUE;
    }

    return AE_OK;
}

static
VOID
AcpiDeviceCheck(
    _In_ ACPI_HANDLE Handle,
    _In_ UINT32 Type)
{
    PFDO_DEVICE_DATA FdoData = ReadPointerAcquire((PVOID *)&AcpiDeviceCheckStarted);
    ACPI_DEVICE_CHECK_WALK Walk;
    struct acpi_device *Parent;
    ACPI_OBJECT_TYPE ObjectType;
    ACPI_HANDLE Scope;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    /* Until the boot enumeration has walked the tree, it exposes whatever is present itself */
    if (FdoData == NULL)
        return;

    if (ACPI_FAILURE(AcpiGetType(Handle, &ObjectType)) || ObjectType != ACPI_TYPE_DEVICE ||
        ACPI_FAILURE(AcpiGetParent(Handle, &Scope)))
    {
        return;
    }

    Walk.FdoData = FdoData;
    Walk.AbsentLevel = ACPI_UINT32_MAX;
    Walk.Changed = FALSE;

    KeWaitForSingleObject(&AcpiDeviceCheckLock, Executive, KernelMode, FALSE, NULL);

    /* ACPI 6.5 table 5.187: a Device Check re-enumerates from the parent, a Bus Check from the notified device */
    Parent = AcpiDeviceCheckAncestor(Handle);
    if (Parent != NULL)
    {
        Walk.Only = Type == ACPI_NOTIFY_BUS_CHECK ? Handle : NULL;
        if (Walk.Only == NULL && Scope != Parent->handle)
            DPRINT1("ACPI: Device Check under %p, which has no device of its own\n", Scope);
        AcpiWalkNamespace(ACPI_TYPE_DEVICE, Scope, ACPI_UINT32_MAX, AcpiDeviceCheckNode, NULL, &Walk, NULL);
    }

    KeReleaseMutex(&AcpiDeviceCheckLock, FALSE);

    if (Walk.Changed)
        Bus_InvalidateUnreportedRelations(FdoData);
}

static
VOID
NTAPI
AcpiDeviceDepartureWorker(
    _In_ PVOID Context)
{
    PFDO_DEVICE_DATA FdoData = ReadPointerAcquire((PVOID *)&AcpiDeviceCheckFdo);
    LIST_ENTRY Departed;
    KIRQL OldIrql;

    UNREFERENCED_PARAMETER(Context);
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(FdoData != NULL);

    InitializeListHead(&Departed);

    KeWaitForSingleObject(&AcpiDeviceCheckLock, Executive, KernelMode, FALSE, NULL);

    KeAcquireSpinLock(&AcpiDepartedLock, &OldIrql);
    while (!IsListEmpty(&AcpiDepartedDevices))
        InsertTailList(&Departed, RemoveHeadList(&AcpiDepartedDevices));
    KeReleaseSpinLock(&AcpiDepartedLock, OldIrql);
    ASSERT(!IsListEmpty(&Departed));

    while (!IsListEmpty(&Departed))
    {
        struct acpi_device *Device = CONTAINING_RECORD(RemoveHeadList(&Departed), struct acpi_device, departed);

        ASSERT(Device->handle == AcpiDepartedHandle);
        ASSERT(Device->pdo == NULL);
        acpi_bus_detach(Device);
    }

    KeReleaseMutex(&AcpiDeviceCheckLock, FALSE);

    Bus_InvalidateUnreportedRelations(FdoData);
}

/* Runs as ACPICA deletes the node, under its namespace locks: it must neither call ACPICA nor wait for its callers */
void
acpi_bus_data_handler(
    ACPI_HANDLE Handle,
    void *Context)
{
    PFDO_DEVICE_DATA FdoData = ReadPointerAcquire((PVOID *)&AcpiDeviceCheckFdo);
    struct acpi_device *Device = Context;
    PLIST_ENTRY Entry;
    BOOLEAN Found = FALSE;
    BOOLEAN Queue;
    KIRQL OldIrql;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(Device != NULL);
    ASSERT(Device->handle == Handle);

    /* AcpiTerminate deletes the whole namespace: no device departs */
    if (AcpiGbl_Shutdown)
        return;

    ASSERT(FdoData != NULL);

    ExAcquireFastMutex(&FdoData->Mutex);
    for (Entry = FdoData->ListOfPDOs.Flink; Entry != &FdoData->ListOfPDOs; Entry = Entry->Flink)
    {
        PPDO_DEVICE_DATA PdoData = CONTAINING_RECORD(Entry, PDO_DEVICE_DATA, Link);

        if (PdoData->AcpiHandle != Handle)
            continue;

        ASSERT(!PdoData->Missing);
        ASSERT(PdoData->Common.Self == Device->pdo);
        ASSERT(!Found);
        Found = TRUE;
        PdoData->Missing = TRUE;
        WritePointerRelease((PVOID *)&PdoData->AcpiHandle, AcpiDepartedHandle);
    }
    ExReleaseFastMutex(&FdoData->Mutex);

    ASSERT(Device->pdo == NULL || Found);
    Device->pdo = NULL;
    Device->handle = AcpiDepartedHandle;

    KeAcquireSpinLock(&AcpiDepartedLock, &OldIrql);
    Queue = IsListEmpty(&AcpiDepartedDevices);
    InsertTailList(&AcpiDepartedDevices, &Device->departed);
    KeReleaseSpinLock(&AcpiDepartedLock, OldIrql);

    if (Queue)
        ExQueueWorkItem(&AcpiDepartureWorkItem, DelayedWorkQueue);
}

VOID
AcpiSystemNotify(
    _In_ ACPI_HANDLE Handle,
    _In_ UINT32 Type,
    _In_opt_ PVOID Context)
{
    if (Type == ACPI_NOTIFY_DEVICE_CHECK || Type == ACPI_NOTIFY_BUS_CHECK)
        AcpiDeviceCheck(Handle, Type);

    acpi_bus_notify(Handle, Type, Context);
}

VOID
AcpiDeviceCheckInitialize(
    _In_ PFDO_DEVICE_DATA FdoData)
{
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(ReadPointerAcquire((PVOID *)&AcpiDeviceCheckFdo) == NULL);

    KeInitializeMutex(&AcpiDeviceCheckLock, 0);
    KeInitializeSpinLock(&AcpiDepartedLock);
    InitializeListHead(&AcpiDepartedDevices);
    ExInitializeWorkItem(&AcpiDepartureWorkItem, AcpiDeviceDepartureWorker, NULL);
    WritePointerRelease((PVOID *)&AcpiDeviceCheckFdo, FdoData);
}

VOID
AcpiDeviceCheckStart(VOID)
{
    PFDO_DEVICE_DATA FdoData = ReadPointerAcquire((PVOID *)&AcpiDeviceCheckFdo);

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(FdoData != NULL);
    ASSERT(ReadPointerAcquire((PVOID *)&AcpiDeviceCheckStarted) == NULL);

    WritePointerRelease((PVOID *)&AcpiDeviceCheckStarted, FdoData);
}
