/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A notification leaves the status of its device alone, and a departed device leaves the device tree
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/bus/acpi/busmgr/bus.c"
#include <hostrt.h>
#include <stdio.h>

static const char *Scenario;
#define CHECK(e, Format, ...) HOST_CHECK_MSG(e, "[%s] " Format, Scenario, ##__VA_ARGS__)

static UCHAR DepartedNode[64], NotifiedNode;
ACPI_HANDLE const AcpiDepartedHandle = DepartedNode;
static struct acpi_device *NotifiedDevice;
static PVOID Freed[4];
static int StatusReads, Wakes, SlotNotifies, DriverNotifies, Removes;

/* Device status belongs to the Device Check walk, which holds AcpiDeviceCheckLock: the notify path must leave it */
ACPI_STATUS acpi_evaluate_integer(ACPI_HANDLE Handle, ACPI_STRING Path, ACPI_OBJECT_LIST *Arguments, unsigned long long *Data)
{
    StatusReads++;
    *Data = 0xF;
    return AE_OK;
}

ACPI_STATUS AcpiGetData(ACPI_HANDLE Handle, ACPI_OBJECT_HANDLER Handler, void **Data)
{
    HOST_CHECK(Handler == acpi_bus_data_handler);
    *Data = NotifiedDevice != NULL && NotifiedDevice->handle == Handle ? NotifiedDevice : NULL;
    return *Data != NULL ? AE_OK : AE_NOT_FOUND;
}

void acpi_bus_data_handler(ACPI_HANDLE Handle, void *Context) { }
VOID AcpiPciSlotNotify(ACPI_HANDLE Handle, UINT32 Type) { SlotNotifies++; }
VOID AcpiWakeSignal(ACPI_HANDLE Handle) { Wakes++; }
VOID AcpiWakeRemoveDevice(struct acpi_device *Device) { HOST_CHECK(Device->parent == NULL && list_empty(&Device->children)); }
static void DriverNotify(struct acpi_device *Device, UINT32 Type) { DriverNotifies++; }

VOID NTAPI ExFreePoolWithTag(PVOID Pool, ULONG Tag)
{
    HOST_CHECK(Tag == 'DpcA' && Removes < (int)RTL_NUMBER_OF(Freed));
    Freed[Removes++] = Pool;
}

static void TreeDevice(struct acpi_device *Device, struct acpi_device *Parent)
{
    RtlZeroMemory(Device, sizeof(*Device));
    INIT_LIST_HEAD(&Device->children);
    Device->parent = Parent;
    if (Parent)
        list_add_tail(&Device->node, &Parent->children);
    else
        INIT_LIST_HEAD(&Device->node);
}

int main(void)
{
    static const UINT32 Types[] = { ACPI_NOTIFY_BUS_CHECK, ACPI_NOTIFY_DEVICE_CHECK, ACPI_NOTIFY_DEVICE_WAKE };
    static struct acpi_driver Driver, NotifyDriver = { .flags = ACPI_DRIVER_ALL_NOTIFY_EVENTS, .ops.notify = DriverNotify };
    static struct acpi_device P, X, Y, Z, W, N;
    struct acpi_device_status Before;

    Scenario = "a notification leaves the device status to the Device Check walk";
    TreeDevice(&P, NULL);
    TreeDevice(&N, &P);
    N.handle = &NotifiedNode;
    N.driver = &NotifyDriver;
    N.status.present = N.status.enabled = N.status.functional = 1;
    NotifiedDevice = &N;
    for (ULONG Index = 0; Index < 2 * RTL_NUMBER_OF(Types); Index++)
    {
        P.status.present = Index >= RTL_NUMBER_OF(Types);
        N.status.present = 0;
        Before = N.status;
        acpi_bus_notify(N.handle, Types[Index % RTL_NUMBER_OF(Types)], NULL);
        CHECK(StatusReads == 0, "type 0x%x evaluated _STA outside the Device Check lock", Types[Index % RTL_NUMBER_OF(Types)]);
        CHECK(RtlEqualMemory(&Before, &N.status, sizeof(Before)), "type 0x%x wrote the device status, parent present %d",
              Types[Index % RTL_NUMBER_OF(Types)], P.status.present);
    }
    CHECK(Wakes == 2 && SlotNotifies == 6 && DriverNotifies == 6, "%d wakes, %d slot notifies, %d driver notifies", Wakes,
          SlotNotifies, DriverNotifies);

    Scenario = "a departed device leaves the tree";
    TreeDevice(&P, NULL);
    TreeDevice(&X, &P);
    TreeDevice(&Y, &P);
    TreeDevice(&Z, &X);
    X.handle = Z.handle = AcpiDepartedHandle;
    acpi_bus_detach(&X);
    CHECK(Removes == 1 && Freed[0] == &X, "departed device not freed");
    CHECK(P.children.next == &Y.node && P.children.prev == &Y.node, "departed device still a child of its parent");
    CHECK(Z.parent == NULL && list_empty(&Z.node), "child left pointing to the departed device");
    acpi_bus_detach(&Z);
    CHECK(Removes == 2 && Freed[1] == &Z, "orphaned child not freed");

    Scenario = "a departed device bound to a busmgr driver";
    TreeDevice(&W, &P);
    W.handle = AcpiDepartedHandle;
    W.driver = &Driver;
    acpi_bus_detach(&W);
    CHECK(Removes == 2 && W.parent == NULL && P.children.next == &Y.node, "bound device freed or left in the tree");
    return HOST_CHECK_DONE();
}
