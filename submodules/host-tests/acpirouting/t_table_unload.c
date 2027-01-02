/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Firmware unloads a table by the number of its handle, with its device in use and a notification on the way
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define AML_HOST_NOTIFICATIONS
#include "aml_host.h"
#include "memio.h"
#include "event.h"
#include <wdmguid.h>
#include <poclass.h>

#define KEYBOARD "\\_SB.DOCK.KEYB"

NTSTATUS NTAPI ZwOpenKey(PHANDLE Key, ACCESS_MASK Access, POBJECT_ATTRIBUTES Attributes) { return STATUS_OBJECT_NAME_NOT_FOUND; }

static UCHAR Loaded[1024];
static SIZE_T LoadedSize;
static AML_NODE *Queue[8];
static ULONG Queued, Checks, Forgotten, Matched, Work;
static HAL_ACPI_PCI_ROUTE_ENTRY *LbpRoutes;
static LONG LbpRouteCount;
static PBUS_DEVICE LbpFunctions;
static AML_EVENTS *LbpEvents = (AML_EVENTS *)&Queued;
static LONG LbpFinalizeQueued;
static WORK_QUEUE_ITEM LbpFinalizeItem;

BOOLEAN LbpNotificationsPending(VOID) { return Queued != 0; }
VOID LbpRememberLink(AML_NODE *Node, const AML_VALUE *Settings) { HOST_CHECK(0); }
static int LbpNotify(AML_CONTEXT *Context, AML_NODE *Node, uint64_t Code) { HOST_CHECK(Code == 1); Queue[Queued++] = Node; return 1; }
static const uint8_t *FindLoaded(unsigned Index, size_t *Size) { *Size = LoadedSize; return Index ? NULL : Loaded; }
void AmlForgetEvents(AML_EVENTS *Events, const AML_TABLE *Table) { ++Forgotten; }
AML_EVENT_STATUS AmlMatchEvents(AML_EVENTS *Events) { ++Matched; return AmlEventSuccess; }
VOID NTAPI ExQueueWorkItem(PWORK_QUEUE_ITEM Item, WORK_QUEUE_TYPE Type) { HOST_CHECK(Item == &LbpFinalizeItem); ++Work; }
VOID NTAPI IoInvalidateDeviceRelations(PDEVICE_OBJECT Object, DEVICE_RELATION_TYPE Type) { HOST_CHECK(Type == BusRelations); ++Checks; }
static VOID LbpStopGpioWaits(PBUS_DEVICE Device) { }
BOOLEAN LbpRegionRegistration(PBUS_DEVICE Bus, AML_NODE *Node, ULONG Space, BOOLEAN Available) { HOST_CHECK(0); return STATUS_SUCCESS; }
static NTSTATUS LbpLoadNamespace(VOID) { return STATUS_SUCCESS; }
static VOID LbpRefreshSerial(AML_NODE *Root) { }
static NTSTATUS LbpReadRoutes(AML_NODE *Namespace, HAL_ACPI_PCI_ROUTE_ENTRY **Routes, PULONG Count) { return STATUS_SUCCESS; }
BOOLEAN NTAPI LbpRoute(ULONG Segment, UCHAR Number, UCHAR Device, UCHAR Function, UCHAR Pin, PULONG Gsi, PUCHAR Polarity, PUCHAR Trigger) { return FALSE; }
VOID NTAPI HalpSetPciRoutingMap(const HAL_ACPI_PCI_ROUTE_ENTRY *Routes, ULONG Count) { HOST_CHECK(0); }
VOID NTAPI HalpRegisterPciRouteQuery(PHAL_ACPI_PCI_ROUTE_QUERY Query) { HOST_CHECK(0); }
VOID NTAPI HalpSetAcpiInterruptShape(ULONG Gsi, UCHAR Polarity, UCHAR Trigger) { }
VOID NTAPI HalpConfigurePciRootBridge(const HAL_ACPI_PCI_ROOT_INFO *Root) { HOST_CHECK(0); }
VOID LbpCreateButton(PBUS_DEVICE Device, ULONG Caps) { HOST_CHECK(0); }
VOID LbpCreateThermal(PBUS_DEVICE Device) { HOST_CHECK(0); }

NTSTATUS
LbpCreateChild(PBUS_DEVICE Parent, PBUS_DEVICE *Child)
{
    *Child = calloc(1, sizeof(**Child));
    (*Child)->Parent = Parent;
    InsertTailList(&Parent->Children, &(*Child)->Link);
    return STATUS_SUCCESS;
}

AML_NODE *LbpFirmwareRoot(VOID) { return LbpNamespace; }

#include "ntos/bus/acpiids.c"
#include "table_unload_controller.h"
#include "table_unload_events.h"
#include "faulty_resources.h"
#include "faulty_devices.h"
#include "table_unload.h"

static AML_ERROR
Run(PCSTR Name)
{
    BUS_HEAP Heap = {0};
    AML_CONTEXT Context;
    AML_VALUE Result;
    AML_ERROR Error;
    int Success;

    LbpAcquireAml();
    LbpOpenContext(&Context, &Heap);
    Context.EventDevice = &Bus;
    Success = AmlEvaluate(&Context, AmlChild(Firmware("\\_SB.DOCK"), Name), NULL, 0, &Result);
    Error = Context.Error;
    HOST_CHECK(Success || Error != AmlNoError);
    LbpFreeHeap(&Heap);
    LbpReleaseAml();
    return Success ? AmlNoError : Error;
}

static VOID
TryUnload(VOID)
{
    HOST_CHECK(!LbpAmlOwned());
    HOST_CHECK(Run("DROP") == AmlBusy);
    HOST_CHECK(LbpTables.Active && !LbpTables.Retired && !Forgotten);
}

static AML_NODE *Find(PCSTR Path) { return AmlPath(LbpNamespace, Path, strlen(Path)); }

/* What the notification finds when its turn comes */
static PBUS_DEVICE
Deliver(VOID)
{
    PBUS_DEVICE Device;

    HOST_CHECK(Queued != 0);
    LbpAcquireAml();
    Device = LbpController(Queue[0]);
    memmove(Queue, Queue + 1, sizeof(Queue) - sizeof(Queue[0]));
    --Queued;
    LbpReleaseAml();
    return Device;
}

static VOID
Scan(BOOLEAN Initial)
{
    KeWaitForSingleObject(&Bus.Lock, Executive, KernelMode, FALSE, NULL);
    HOST_CHECK(LbpScanAcpi(&Bus, Initial) == STATUS_SUCCESS);
    KeReleaseMutex(&Bus.Lock, FALSE);
}

static ULONG
Present(VOID)
{
    PLIST_ENTRY Link;
    ULONG Count = 0;

    for (Link = Bus.Children.Flink; Link != &Bus.Children; Link = Link->Flink)
        Count += !CONTAINING_RECORD(Link, BUS_DEVICE, Link)->Absent;
    return Count;
}

static VOID
Remove(PBUS_DEVICE Device)
{
    RemoveEntryList(&Device->Link);
    LbpDetachNode(Device);
    HOST_CHECK(!Device->Node);
    if (Device->Resources)
        ExFreePoolWithTag(Device->Resources, BUS_TAG);
    if (Device->FirmwareRequirements)
        ExFreePoolWithTag(Device->FirmwareRequirements, BUS_TAG);
    ExFreePoolWithTag(Device->Names, BUS_TAG);
    free(Device);
}

int
main(void)
{
    PBUS_DEVICE Device, Again;
    AML_NODE *Note = NULL;
    size_t Bytes;
    FILE *File = fopen(LOADED_AML, "rb");
    AML_NODE *Node;
    ULONG I;

    HOST_CHECK(File != NULL);
    if (!File)
        return HOST_CHECK_DONE();
    LoadedSize = fread(Loaded, 1, sizeof(Loaded), File);
    fclose(File);
    LoadFirmware(TEST_AML);
    LbpTables.Allocate = LbpAllocateTable;
    LbpTables.Free = LbpFreeTable;
    LbpTables.CanUnload = LbpCanUnload;
    LbpTables.Changed = LbpTablesChanged;
    LbpTables.Find = FindLoaded;
    KeInitializeMutex(&Bus.Lock, 0);
    InitializeListHead(&Bus.Children);
    InitializeListHead(&LbpWaiters);
    Scan(TRUE);
    HOST_CHECK(Present() == 1);

    /* The handle becomes a number, and the number unloads the table */
    HOST_CHECK(Run("ADDT") == AmlNoError);
    HOST_CHECK(Find(KEYBOARD) && Read("\\_SB.DOCK.HNDL") != 0 && Matched == 1);
    HOST_CHECK(Queued == 1 && Queue[0] == Find(KEYBOARD) && !Deliver());
    DuringSleep = TryUnload;
    HOST_CHECK(Run("HOLD") == AmlNoError);
    HOST_CHECK(!DuringSleep && Slept == 20 && IsListEmpty(&LbpWaiters) && Find(KEYBOARD));
    HOST_CHECK(Run("DELT") == AmlNoError);
    HOST_CHECK(!Find(KEYBOARD) && !Read("\\_SB.DOCK.HNDL") && Forgotten == 1);
    HOST_CHECK(!Checks);
    /* The notification that was on its way finds no device, and the table goes after it */
    HOST_CHECK(Queued == 1 && LbpTables.Retired);
    if (Queued)
        HOST_CHECK(!Deliver());
    HOST_CHECK(!LbpTables.Retired && !LbpTables.Active && !LbpTables.Bytes);

    /* Numbers of a table that is gone, of none, and 0 unload nothing */
    HOST_CHECK(Run("ADDT") == AmlNoError && Queued == 1 && !Deliver());
    HOST_CHECK(Read("\\_SB.DOCK.OLDH") != 0 && Read("\\_SB.DOCK.OLDH") != Read("\\_SB.DOCK.HNDL"));
    HOST_CHECK(Run("STAL") == AmlInvalidObjectType);
    HOST_CHECK(Run("STRY") == AmlInvalidObjectType);
    HOST_CHECK(Run("NULH") == AmlInvalidObjectType);
    HOST_CHECK(Find(KEYBOARD) != NULL && !LbpTables.Retired);

    /* The device in use goes with its table, but its node stays until the device is removed */
    Bus.Rescan = TRUE;
    Scan(FALSE);
    Node = Find(KEYBOARD);
    Device = Node ? Node->Binding : NULL;
    HOST_CHECK(Device && Device->Node == Node && Present() == 2);
    HOST_CHECK(Run("MARK") == AmlNoError && Run("WRIT") == AmlNoError);
    if (Node)
        Note = AmlChild(Node, "NOTE");
    HOST_CHECK(Note && Note->Value.Kind == AmlString && !strcmp((PCSTR)Note->Value.Bytes, "keyboard"));
    HOST_CHECK(Run("DELT") == AmlNoError);
    HOST_CHECK(!Find(KEYBOARD) && !Read("\\_SB.DOCK.HNDL"));
    HOST_CHECK(Bus.Rescan && Checks == 1);
    while (Queued)
        (void)Deliver();
    HOST_CHECK(LbpTables.Retired != NULL);
    if (Device && LbpTables.Retired)
    {
        HOST_CHECK(Device->Node == Node && Node->Binding == Device && !memcmp(Node->Name, "KEYB", 4));
        /* What methods replace meanwhile does not pile up, and the values of the table that is going stay */
        Bytes = LbpTables.Bytes;
        for (I = 0; I < 20; ++I)
            HOST_CHECK(Run("WRIT") == AmlNoError);
        HOST_CHECK_MSG(LbpTables.Bytes == Bytes, "%zu bytes became %zu", Bytes, LbpTables.Bytes);
        HOST_CHECK(Note && !strcmp((PCSTR)Note->Value.Bytes, "keyboard"));
        /* The table comes back before anyone looked: another device, and the first one is still on its way out */
        HOST_CHECK(Run("ADDT") == AmlNoError && Queued == 1 && !Deliver());
        HOST_CHECK(Find(KEYBOARD) && Find(KEYBOARD) != Node && !Find(KEYBOARD)->Binding);
        Scan(FALSE);
        Again = Find(KEYBOARD)->Binding;
        HOST_CHECK(Again && Again != Device && !Again->Absent && Device->Absent && Present() == 2);
        Remove(Device);
        HOST_CHECK(!LbpTables.Retired && LbpTables.Active && Find(KEYBOARD)->Binding == Again);

        /* Both steps in one method */
        Checks = 0;
        HOST_CHECK(Run("CYCL") == AmlNoError);
        HOST_CHECK(Queued == 2 && Queue[0] != Queue[1] && Queue[1] == Find(KEYBOARD) && Checks == 1);
        while (Queued)
            (void)Deliver();
        Scan(FALSE);
        HOST_CHECK(Again->Absent && Present() == 2);
        Remove(Again);
        HOST_CHECK(!LbpTables.Retired && LbpTables.Active);
        Again = Find(KEYBOARD)->Binding;
        HOST_CHECK(Again && !Again->Absent);
        HOST_CHECK(Run("DELT") == AmlNoError && Queued == 1);
        (void)Deliver();
        Scan(FALSE);
        HOST_CHECK(Present() == 1);
        Remove(Again);
        HOST_CHECK(!LbpTables.Retired && !LbpTables.Active);

        /* A name that holds a number does not take the handle itself */
        HOST_CHECK(Run("STOR") == AmlInvalidObjectType && !Read("\\_SB.DOCK.OLDH") && Read("\\_SB.DOCK.HNDL") != 0);
        HOST_CHECK(Run("DELT") == AmlNoError && Queued == 1 && !Deliver() && !LbpTables.Active && !LbpTables.Retired);

        /* The handle itself, in a local variable */
        Bytes = LbpTables.Bytes;
        for (I = 0; I < 3; ++I)
            HOST_CHECK(Run("LOCL") == AmlNoError && !Find(KEYBOARD) && !LbpTables.Retired && LbpTables.Bytes == Bytes);
    }
    return HOST_CHECK_DONE();
}
