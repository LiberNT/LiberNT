/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     No output of an adapter that is being removed can be opened, until the removal is cancelled or over
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "drivers/directx/dxgkrnl/display.c"
/* The test counts these calls itself */
#define DxgkNotifyDesktopDisplaysAdded AdapterNotifiesDisplaysAdded
#include "drivers/directx/dxgkrnl/adapter.c"
#undef DxgkNotifyDesktopDisplaysAdded
#include <hostrt.h>

#define OUTPUTS 3

static DXGKRNL_ADAPTER Adapter, OtherAdapter;
static DXGKP_DISPLAY_BRIDGE Bridge;
static DEVICE_OBJECT BridgeDevice;
/* The outputs 1 and 2 of the adapter, and one of the other adapter */
static DXGKP_SOURCE_DISPLAY Displays[OUTPUTS];
static DEVICE_OBJECT Devices[OUTPUTS];
static ULONG Updates;
static DRIVER_OBJECT BusDriver;
static DEVICE_OBJECT Pdo, Fdo;
static ULONG LowerCalls;

PDEVICE_OBJECT GDxgControlDeviceObject;

VOID
DxgkNotifyDesktopDisplaysAdded(VOID)
{
    ULONG i;

    for (i = 0; i < OUTPUTS; i++)
        HOST_CHECK_MSG(KeReadStateMutex(&Displays[i].Mutex) == 1, "win32k is told with the mutex of display %u held", i);
    Updates++;
}

static NTSTATUS
Open(PDEVICE_OBJECT Device)
{
    ULONG Completed = HostCompletedIrps;
    PIRP Irp = HostAllocateIrp(1);
    NTSTATUS Status = STATUS_PENDING, Result;
    ULONG i;

    Irp->IoStatus.Information = FILE_OPENED;
    IoSetNextIrpStackLocation(Irp);
    HOST_CHECK(DxgkDisplayDispatchCreate(Device, Irp, &Status));
    Result = Irp->IoStatus.Status;
    HOST_CHECK(Status == Result && Irp->IoStatus.Information == 0 && HostCompletedIrps == Completed + 1);
    IoFreeIrp(Irp);
    for (i = 0; i < OUTPUTS; i++)
        HOST_CHECK_MSG(KeReadStateMutex(&Displays[i].Mutex) == 1, "an open keeps the mutex of display %u", i);
    return Result;
}

static VOID
CloseDevice(PDEVICE_OBJECT Device)
{
    PIRP Irp = HostAllocateIrp(1);
    NTSTATUS Status = STATUS_PENDING;

    IoSetNextIrpStackLocation(Irp);
    HOST_CHECK(DxgkDisplayDispatchClose(Device, Irp, &Status));
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "a close returns 0x%08X", Status);
    IoFreeIrp(Irp);
}

static NTSTATUS NTAPI
BusDispatch(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    LowerCalls++;
    Irp->IoStatus.Status = STATUS_SUCCESS;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return STATUS_SUCCESS;
}

/* The request goes to the bus driver only when dxgkrnl does not refuse it */
static NTSTATUS
Pnp(PDXGKRNL_ADAPTER Target, UCHAR MinorFunction)
{
    PIRP Irp = HostAllocateIrp(3);
    PIO_STACK_LOCATION Stack;
    NTSTATUS Status;

    BusDriver.MajorFunction[IRP_MJ_PNP] = BusDispatch;
    Pdo.DriverObject = &BusDriver;
    Pdo.StackSize = 1;
    Fdo.DeviceExtension = Target;
    Target->LowerDeviceObject = &Pdo;
    KeInitializeEvent(&Target->PnpStartIdleEvent, NotificationEvent, TRUE);
    IoSetNextIrpStackLocation(Irp);
    Stack = IoGetCurrentIrpStackLocation(Irp);
    Stack->MajorFunction = IRP_MJ_PNP;
    Stack->MinorFunction = MinorFunction;
    Stack->DeviceObject = &Fdo;
    LowerCalls = 0;
    Status = DxgkpMiniportPnpDispatch(&Fdo, Irp);
    HOST_CHECK(Status == Irp->IoStatus.Status);
    HOST_CHECK_MSG(LowerCalls == (NT_SUCCESS(Status) ? 1 : 0), "request %u reaches the bus driver %u times", MinorFunction, LowerCalls);
    IoFreeIrp(Irp);
    return Status;
}

/* Bit 0 is the first output, which the bridge serves; bit 3 is the output of the other adapter */
static VOID
CheckOpens(const char *Case, ULONG Allowed)
{
    NTSTATUS Status;
    ULONG i;

    HOST_CHECK_MSG(Bridge.Rundown.Count == 0, "%s: the bridge is still held", Case);
    for (i = 0; i < OUTPUTS + 1; i++)
    {
        Status = Open(i == 0 ? &BridgeDevice : &Devices[i - 1]);
        HOST_CHECK_MSG(Status == ((Allowed >> i) & 1 ? STATUS_SUCCESS : STATUS_DELETE_PENDING), "%s: an open of %u returns 0x%08X",
                       Case, i, Status);
    }
}

/* An output takes the display it has, then one that was given up, then a new one, which opens at once */
static VOID
TestClaim(VOID)
{
    PDXGKP_SOURCE_DISPLAY Claimed;
    static DRIVER_OBJECT Driver;
    static DEVICE_OBJECT Control = { .DriverObject = &Driver };
    PDEVICE_OBJECT New;

    GDxgControlDeviceObject = &Control;
    (VOID)KeWaitForSingleObject(&g_SourceDisplayTableMutex, Executive, KernelMode, FALSE, NULL);
    HOST_CHECK(DxgkpSourceDisplayClaim(&Adapter, 2, &Claimed) == STATUS_SUCCESS && Claimed == &Displays[1]);
    HOST_CHECK(g_SourceDisplayDevices[OUTPUTS] == NULL);
    HOST_CHECK(DxgkpSourceDisplayClaim(&Adapter, 3, &Claimed) == STATUS_SUCCESS);
    New = g_SourceDisplayDevices[OUTPUTS];
    HOST_CHECK(New != NULL && Claimed == New->DeviceExtension);
    HOST_CHECK_MSG(Claimed->Adapter == &Adapter && Claimed->VidPnSourceId == 3 && !Claimed->RemovePending, "a new display has no adapter");
    HOST_CHECK(KeReadStateMutex(&Claimed->Mutex) == 1);

    (VOID)KeWaitForSingleObject(&Claimed->Mutex, Executive, KernelMode, FALSE, NULL);
    DxgkpSourceDisplaySetAdapter(Claimed, NULL);
    KeReleaseMutex(&Claimed->Mutex, FALSE);
    HOST_CHECK(DxgkpSourceDisplayClaim(&OtherAdapter, 1, &Claimed) == STATUS_SUCCESS);
    HOST_CHECK(Claimed == New->DeviceExtension && Claimed->Adapter == &OtherAdapter && Claimed->VidPnSourceId == 1 && !Claimed->RemovePending);
    HOST_CHECK(KeReadStateMutex(&Claimed->Mutex) == 1 && g_SourceDisplayDevices[OUTPUTS + 1] == NULL);
    g_SourceDisplayDevices[OUTPUTS] = NULL;
    IoDeleteDevice(New);
    GDxgControlDeviceObject = NULL;
    KeReleaseMutex(&g_SourceDisplayTableMutex, FALSE);
}

static VOID
Start(VOID)
{
    ULONG i;

    RtlZeroMemory(&Bridge, sizeof(Bridge));
    Bridge.Signature = DXGKP_DISPLAY_BRIDGE_SIGNATURE;
    Bridge.DeviceObject = &BridgeDevice;
    Bridge.Adapter = &Adapter;
    ExInitializeRundownProtection(&Bridge.Rundown);
    BridgeDevice.DeviceType = FILE_DEVICE_VIDEO;
    BridgeDevice.DeviceExtension = &Bridge;
    BridgeDevice.ReferenceCount = 0;
    Adapter.DisplayBridge = &Bridge;
    for (i = 0; i < OUTPUTS; i++)
    {
        RtlZeroMemory(&Displays[i], sizeof(Displays[i]));
        Displays[i].Signature = DXGKP_SOURCE_DISPLAY_SIGNATURE;
        Displays[i].VidPnSourceId = i < 2 ? i + 1 : 0;
        Displays[i].Adapter = i < 2 ? &Adapter : &OtherAdapter;
        KeInitializeMutex(&Displays[i].Mutex, 0);
        ExInitializeRundownProtection(&Displays[i].Rundown);
        Devices[i].DeviceExtension = &Displays[i];
        g_SourceDisplayDevices[i] = &Devices[i];
    }
    Updates = 0;
    CheckOpens("before", 15);
}

int
main(void)
{
    PDXGKP_SOURCE_DISPLAY Claimed;

    DxgkDisplayInitializeGlobals();

    /* The query succeeds and another driver refuses it, or the removal is cancelled: every output opens again */
    Start();
    HOST_CHECK(DxgkDisplayBeginRemove(&Adapter));
    CheckOpens("after the query", 8);
    CloseDevice(&BridgeDevice);
    CloseDevice(&Devices[0]);
    HOST_CHECK(Updates == 0);
    DxgkDisplaySetRemovePending(&Adapter, FALSE);
    CheckOpens("cancelled", 15);
    HOST_CHECK_MSG(Updates == 1, "win32k is told %u times that the outputs can be opened again", Updates);
    DxgkDisplaySetRemovePending(&Adapter, FALSE);
    HOST_CHECK_MSG(Updates == 1, "a cancel without a query tells win32k");

    Start();
    TestClaim();

    /* The adapter has one output, the one of the bridge */
    Start();
    Displays[0].Adapter = Displays[1].Adapter = &OtherAdapter;
    HOST_CHECK(DxgkDisplayBeginRemove(&Adapter));
    CheckOpens("the only output is asked", 14);
    DxgkDisplaySetRemovePending(&Adapter, FALSE);
    CheckOpens("the only output stays", 15);
    HOST_CHECK_MSG(Updates == 1, "win32k is told %u times about the only output", Updates);

    /* The query fails here because the first output is open: nothing stays refused */
    Start();
    BridgeDevice.ReferenceCount = 1;
    HOST_CHECK(!DxgkDisplayBeginRemove(&Adapter));
    CheckOpens("refused", 15);
    HOST_CHECK_MSG(Updates == 1, "win32k let go of the other outputs, and is told %u times that they stay", Updates);
    DxgkDisplaySetRemovePending(&Adapter, FALSE);
    CheckOpens("refused and cancelled", 15);
    HOST_CHECK(Updates == 1);

    /* A surprise removal, then the adapter gives its outputs up and another start claims them */
    Start();
    DxgkDisplaySetRemovePending(&Adapter, TRUE);
    CheckOpens("surprise removal", 8);
    DxgkpSourceDisplayUnregisterAll(&Adapter);
    CheckOpens("withdrawn", 8);
    CloseDevice(&Devices[1]);
    HOST_CHECK(Updates == 0);
    (VOID)KeWaitForSingleObject(&g_SourceDisplayTableMutex, Executive, KernelMode, FALSE, NULL);
    HOST_CHECK(NT_SUCCESS(DxgkpSourceDisplayClaim(&Adapter, 1, &Claimed)) && Claimed == &Displays[0]);
    HOST_CHECK(NT_SUCCESS(DxgkpSourceDisplayClaim(&Adapter, 2, &Claimed)) && Claimed == &Displays[1]);
    KeReleaseMutex(&g_SourceDisplayTableMutex, FALSE);
    CheckOpens("claimed again", 14);

    /* The start fails after the claim and gives them up again; the next start gets them */
    DxgkpSourceDisplayUnregisterAll(&Adapter);
    CheckOpens("a failed start", 8);
    (VOID)KeWaitForSingleObject(&g_SourceDisplayTableMutex, Executive, KernelMode, FALSE, NULL);
    HOST_CHECK(NT_SUCCESS(DxgkpSourceDisplayClaim(&Adapter, 1, &Claimed)) && Claimed == &Displays[0]);
    KeReleaseMutex(&g_SourceDisplayTableMutex, FALSE);
    CheckOpens("the next start", 10);

    /* An adapter whose outputs are all displays of their own has no bridge */
    Start();
    DxgkDisplaySetRemovePending(&OtherAdapter, TRUE);
    CheckOpens("the other adapter goes", 7);
    DxgkDisplaySetRemovePending(&OtherAdapter, FALSE);
    CheckOpens("the other adapter stays", 15);
    HOST_CHECK(Updates == 1);
    HOST_CHECK(DxgkDisplayBeginRemove(&OtherAdapter));
    CheckOpens("the other adapter is asked", 7);

    /* The requests of an orderly removal, for the adapter that shows the desktop and for one without a bridge */
    Start();
    HOST_CHECK(Pnp(&Adapter, IRP_MN_QUERY_REMOVE_DEVICE) == STATUS_SUCCESS);
    CheckOpens("query remove", 8);
    HOST_CHECK(Pnp(&Adapter, IRP_MN_CANCEL_REMOVE_DEVICE) == STATUS_SUCCESS);
    CheckOpens("cancel remove", 15);
    HOST_CHECK(Updates == 1);
    BridgeDevice.ReferenceCount = 1;
    HOST_CHECK(Pnp(&Adapter, IRP_MN_QUERY_REMOVE_DEVICE) == STATUS_DEVICE_BUSY);
    CheckOpens("query remove while open", 15);

    Start();
    HOST_CHECK(Pnp(&OtherAdapter, IRP_MN_QUERY_REMOVE_DEVICE) == STATUS_SUCCESS);
    CheckOpens("query remove without a bridge", 7);
    HOST_CHECK(Pnp(&OtherAdapter, IRP_MN_CANCEL_REMOVE_DEVICE) == STATUS_SUCCESS);
    CheckOpens("cancel remove without a bridge", 15);
    HOST_CHECK_MSG(Updates == 1, "win32k is told %u times after the cancel without a bridge", Updates);
    HOST_CHECK(Pnp(&OtherAdapter, IRP_MN_CANCEL_REMOVE_DEVICE) == STATUS_SUCCESS);
    HOST_CHECK(Updates == 1);

    /* The adapter without a bridge goes and starts again */
    HOST_CHECK(Pnp(&OtherAdapter, IRP_MN_QUERY_REMOVE_DEVICE) == STATUS_SUCCESS);
    DxgkpSourceDisplayUnregisterAll(&OtherAdapter);
    CheckOpens("gone without a bridge", 7);
    (VOID)KeWaitForSingleObject(&g_SourceDisplayTableMutex, Executive, KernelMode, FALSE, NULL);
    HOST_CHECK(NT_SUCCESS(DxgkpSourceDisplayClaim(&OtherAdapter, 0, &Claimed)) && Claimed == &Displays[2]);
    KeReleaseMutex(&g_SourceDisplayTableMutex, FALSE);
    CheckOpens("started again without a bridge", 15);
    return HOST_CHECK_DONE();
}
