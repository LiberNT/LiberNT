/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The root hubs of a USB 2 controller and its companion start once each, in every order of timers and threads
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "usbport_fixture.h"
#include "usbport_interface.h"
#include <setjmp.h>

#define COMPANION 0
#define USB2 1
#define MAX_WAITS 500

static struct
{
    USBPORT_DEVICE_EXTENSION Extension;
    UCHAR Miniport[256];
} Usb2;
static USBPORT_MINIPORT_INTERFACE Usb2Interface;
static DEVICE_OBJECT Usb2Fdo, Usb2Pdo;
static USBPORT_RHDEVICE_EXTENSION Usb2RootHub;
static USBPORT_ROOT_HUB_CALLBACK_DATA CallbackData[2];
static const PDEVICE_OBJECT Fdos[2] = { &Fdo, &Usb2Fdo };
static ULONG Started[2], ThreadWaits[2], EndlessWaits;
static LONG Wakes[2];
static ULONG Chirps, References;
static BOOLEAN IsRunning[2], StopsInWait, IsUsb2Leaving;
static USBPORT_DEVICE_EXTENSION Deleted;
static jmp_buf Endless;

static PUSBPORT_DEVICE_EXTENSION ExtensionOf(ULONG i)
{
    return Fdos[i]->DeviceExtension;
}

VOID NTAPI USBPORT_RootHubPowerAndChirpAllCcPorts(PDEVICE_OBJECT FdoDevice)
{
    HOST_CHECK(FdoDevice == &Usb2Fdo && KeGetCurrentIrql() == PASSIVE_LEVEL && !HeldCount);
    HOST_CHECK(!Started[COMPANION]);
    Chirps++;
}

LONG_PTR FASTCALL ObfReferenceObject(PVOID Object)
{
    HOST_CHECK_MSG(IsHeld(&USBPORT_SpinLock), "a controller is referenced when it can be gone already");
    return ++References;
}

LONG_PTR FASTCALL ObfDereferenceObject(PVOID Object)
{
    HOST_CHECK(References);
    return --References;
}

/* The USB 2 controller is removed at the first moment at which nothing keeps it */
static VOID DeleteUsb2(PKSPIN_LOCK Lock)
{
    if (Lock != &USBPORT_SpinLock || !IsUsb2Leaving || References)
        return;
    IsUsb2Leaving = FALSE;
    USBPORT_RemoveUSBxFdo(&Usb2Fdo);
    Deleted = Usb2.Extension;
    Usb2Fdo.DeviceExtension = &Deleted;
}

static VOID NTAPI CheckOneController(PVOID MiniPortExtension)
{
}

static VOID NTAPI HubCallback(PVOID Context)
{
    HOST_CHECK(KeGetCurrentIrql() == PASSIVE_LEVEL && !HeldCount);
    Started[(ULONG_PTR)Context]++;
}

static VOID CountWake(PRKEVENT Event)
{
    if (Event == &Usb2.Extension.WorkerThreadEvent)
        Wakes[USB2] = 1;
}

static VOID CountCompanionWake(VOID)
{
    Wakes[COMPANION] = 1;
}

/* The thread function runs until it would sleep, then it is asked to end */
NTSTATUS NTAPI KeWaitForSingleObject(PVOID Object, KWAIT_REASON Reason, KPROCESSOR_MODE Mode, BOOLEAN Alertable, PLARGE_INTEGER Timeout)
{
    ULONG i;

    for (i = 0; i < 2; i++)
    {
        if (Object == &ExtensionOf(i)->WorkerThreadEvent)
        {
            if (ThreadWaits[i]++)
                ExtensionOf(i)->Flags |= USBPORT_FLAG_WORKER_THREAD_EXIT;
            return STATUS_SUCCESS;
        }
    }
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI PsTerminateSystemThread(NTSTATUS ExitStatus)
{
    return ExitStatus;
}

static VOID RunThread(ULONG i)
{
    if (!Wakes[i] || IsRunning[i])
        return;
    Wakes[i] = 0;
    ThreadWaits[i] = 0;
    IsRunning[i] = TRUE;
    USBPORT_WorkerThread(Fdos[i]);
    IsRunning[i] = FALSE;
    ExtensionOf(i)->Flags &= ~USBPORT_FLAG_WORKER_THREAD_EXIT;
}

static VOID Tick(ULONG i)
{
    KIRQL OldIrql;

    KeRaiseIrql(DISPATCH_LEVEL, &OldIrql);
    USBPORT_SynchronizeControllersStart(Fdos[i]);
    KeLowerIrql(OldIrql);
}

/* While one thread waits, the other one runs */
static VOID WhileWaiting(VOID)
{
    if (++EndlessWaits > MAX_WAITS)
        longjmp(Endless, 1);
    if (StopsInWait)
        Controller.Extension.Flags |= USBPORT_FLAG_WORKER_THREAD_EXIT;
    else
        RunThread(IsRunning[COMPANION] ? USB2 : COMPANION);
}

static VOID Register(ULONG i)
{
    PDEVICE_OBJECT Pdo = i ? &Usb2Pdo : &RootHubPdo;

    HOST_CHECK(QueryHubInterface(Pdo).RootHubInitNotification(Pdo, (PVOID)(ULONG_PTR)i, HubCallback) == STATUS_SUCCESS);
}

static VOID Start(BOOLEAN HasUsb2)
{
    PUSBPORT_DEVICE_EXTENSION Extension;
    ULONG i;

    /* The blocks of the last run are not needed any more */
    while (BlockCount)
    {
        BlockCount--;
        munmap(Blocks[BlockCount].Base, Blocks[BlockCount].Length);
    }
    StartController(0, TOTAL_USB11_BUS_BANDWIDTH);
    Interface.Packet.CheckController = CheckOneController;
    memcpy(&Usb2, &Controller, sizeof(Usb2));
    memcpy(&Usb2Interface, &Interface, sizeof(Interface));
    memset(&Usb2Fdo, 0, sizeof(Usb2Fdo));
    memset(&Usb2Pdo, 0, sizeof(Usb2Pdo));
    memset(&Usb2RootHub, 0, sizeof(Usb2RootHub));
    memset(CallbackData, 0, sizeof(CallbackData));
    memset(Started, 0, sizeof(Started));
    memset(Wakes, 0, sizeof(Wakes));
    memset(IsRunning, 0, sizeof(IsRunning));
    Usb2Fdo.DeviceExtension = &Usb2.Extension;
    Usb2Pdo.DeviceExtension = &Usb2RootHub;
    Usb2.Extension.MiniPortInterface = &Usb2Interface;
    Usb2.Extension.MiniPortExt = Usb2.Miniport;
    Usb2.Extension.RootHubPdo = &Usb2Pdo;
    Usb2.Extension.RootHubPdoExtension = &Usb2RootHub;
    Usb2Interface.Packet.MiniPortFlags = USB_MINIPORT_FLAGS_USB2;
    InitializeListHead(&USBPORT_USB1FdoList);
    InitializeListHead(&USBPORT_USB2FdoList);
    for (i = 0; i < 2; i++)
    {
        Extension = ExtensionOf(i);
        Extension->CommonExtension.SelfDevice = Fdos[i];
        Extension->CommonExtension.PnpStateFlags = USBPORT_PNP_STATE_STARTED;
        Extension->MiniPortFlags |= USBPORT_MPFLAG_INTERRUPTS_ENABLED;
        Extension->RootHubCallbackData = &CallbackData[i];
        InitializeListHead(&Extension->EndpointList);
        InitializeListHead(&Extension->EpStateChangeList);
        InitializeListHead(&Extension->EndpointClosedList);
        InitializeListHead(&Extension->WorkerList);
        InitializeListHead(&Extension->DoneTransferList);
        InitializeListHead(&Extension->MapTransferList);
    }
    RootHub.RootHubCallbackData = &CallbackData[COMPANION];
    Usb2RootHub.RootHubCallbackData = &CallbackData[USB2];
    RootHub.FdoDevice = &Fdo;
    Usb2RootHub.FdoDevice = &Usb2Fdo;
    USBPORT_AddUSB1Fdo(&Fdo);
    if (HasUsb2)
    {
        Controller.Extension.Flags |= USBPORT_FLAG_COMPANION_HC;
        USBPORT_AddUSB2Fdo(&Usb2Fdo);
    }
    EventHook = CountWake;
    SignalHook = CountCompanionWake;
    WaitHook = WhileWaiting;
    StopsInWait = IsUsb2Leaving = FALSE;
    Chirps = References = 0;
    HostSetInterruptTime(1000);
    EndlessWaits = 0;
}

/* One controller. The thread is late by some ticks of the timer */
static VOID TestLateThread(VOID)
{
    ULONG Late, i;

    for (Late = 0; Late < 5; Late++)
    {
        Start(FALSE);
        Register(COMPANION);
        for (i = 0; i < Late; i++)
            Tick(COMPANION);
        for (i = 0; i < 6; i++)
        {
            RunThread(COMPANION);
            Tick(COMPANION);
        }
        RunThread(COMPANION);
        HOST_CHECK_MSG(Started[COMPANION] == 1, "a thread that is %u ticks late: the root hub is started %u times", (unsigned)Late,
                       (unsigned)Started[COMPANION]);
    }
}

/* Every order of five steps: the timers, the threads and the arrival of the hubs */
static VOID TestOrders(VOID)
{
    static const char *const Names[] = { "tick1 ", "tick2 ", "work1 ", "work2 ", "hub1 ", "hub2 " };
    ULONG Order, Left, Step, i, Bad[2] = { 0, 0 }, Hangs = 0;
    char First[2][64] = { "", "" }, Text[64];

    for (Order = 0; Order < 6 * 6 * 6 * 6 * 6 * 6; Order++)
    {
        BOOLEAN IsRegistered[2] = { FALSE, FALSE };

        Start(TRUE);
        Text[0] = 0;
        if (setjmp(Endless))
        {
            if (!Hangs++)
                HOST_CHECK_MSG(FALSE, "%s: a thread waits for ever", Text);
            continue;
        }
        for (i = 0, Left = Order; i < 6; i++, Left /= 6)
        {
            Step = Left % 6;
            strcat(Text, Names[Step]);
            if (Step < 2)
                Tick(Step);
            else if (Step < 4)
                RunThread(Step - 2);
            else if (!IsRegistered[Step - 4])
            {
                IsRegistered[Step - 4] = TRUE;
                Register(Step - 4);
            }
        }
        for (i = 0; i < 2; i++)
            if (!IsRegistered[i])
                Register(i);
        for (i = 0; i < 8; i++)
        {
            RunThread(USB2);
            RunThread(COMPANION);
            Tick(USB2);
            Tick(COMPANION);
        }
        HOST_CHECK(!References && Chirps == 1);
        for (i = 0; i < 2; i++)
            if (Started[i] != 1 && !Bad[i]++)
                strcpy(First[i], Text);
    }
    HOST_CHECK_MSG(!Bad[COMPANION], "the companion's root hub is not started once in %u orders, first %s", (unsigned)Bad[COMPANION],
                   First[COMPANION]);
    HOST_CHECK_MSG(!Bad[USB2], "the USB 2 root hub is not started once in %u orders, first %s", (unsigned)Bad[USB2], First[USB2]);
    HOST_CHECK_MSG(!Hangs, "a thread waits for ever in %u orders", (unsigned)Hangs);
}

/* The companion is stopped while its thread waits for the USB 2 controller, whose thread does nothing any more */
static VOID TestStopWhileWaiting(VOID)
{
    Start(TRUE);
    Register(COMPANION);
    Tick(COMPANION);
    StopsInWait = TRUE;
    if (setjmp(Endless))
        HOST_CHECK_MSG(FALSE, "the thread of the companion does not end");
    else
        RunThread(COMPANION);
}

/* No USB 2 controller comes, or it does not start: the companion starts alone after 30 seconds */
static VOID TestMissingUsb2(VOID)
{
    ULONG IsListed;

    for (IsListed = 0; IsListed < 2; IsListed++)
    {
        Start(TRUE);
        Usb2.Extension.CommonExtension.PnpStateFlags = 0;
        if (!IsListed)
            USBPORT_RemoveUSBxFdo(&Usb2Fdo);
        if (setjmp(Endless))
        {
            HOST_CHECK_MSG(FALSE, "listed %u: the thread of the companion waits for ever", (unsigned)IsListed);
            continue;
        }
        Register(COMPANION);
        HostSetInterruptTime(1000 + USBPORT_COMPANION_WAIT_TIMEOUT - 1);
        Tick(COMPANION);
        RunThread(COMPANION);
        HOST_CHECK(!Started[COMPANION] && !Wakes[USB2]);
        HostSetInterruptTime(1000 + USBPORT_COMPANION_WAIT_TIMEOUT);
        Tick(COMPANION);
        RunThread(COMPANION);
        HOST_CHECK_MSG(Started[COMPANION] == 1 && !Chirps, "listed %u: the companion does not start alone", (unsigned)IsListed);
    }
}

/* A sleeping controller finds no devices, so the companion does not wait for it */
static VOID TestSleepingUsb2(VOID)
{
    ULONG i;

    Start(TRUE);
    Usb2.Extension.Flags |= USBPORT_FLAG_HC_SUSPEND;
    Register(COMPANION);
    for (i = 0; i < 3; i++)
    {
        Tick(COMPANION);
        RunThread(COMPANION);
    }
    HOST_CHECK(Started[COMPANION] == 1 && !Chirps && !Wakes[USB2]);
    Register(USB2);
    RunThread(USB2);
    HOST_CHECK(Started[USB2] == 1 && !Chirps);
}

/* The companion does not wait for its next timer. Without a hub that waits its thread is left alone */
static VOID TestRelease(VOID)
{
    Start(TRUE);
    Register(USB2);
    RunThread(USB2);
    HOST_CHECK(Started[USB2] == 1 && !Wakes[COMPANION] && !(Usb2.Extension.Flags & USBPORT_FLAG_RH_INIT_CALLBACK));
    Start(TRUE);
    Register(COMPANION);
    Tick(COMPANION);
    if (setjmp(Endless))
    {
        HOST_CHECK_MSG(FALSE, "the thread of the companion waits for ever");
        return;
    }
    RunThread(USB2);
    RunThread(COMPANION);
    HOST_CHECK(Started[COMPANION] == 1 && !PoolBlocks);
    HOST_CHECK(!((Usb2.Extension.Flags | Controller.Extension.Flags) & USBPORT_FLAG_RH_INIT_CALLBACK));
}

static VOID TestCallbackData(VOID)
{
    PUSBPORT_ROOT_HUB_CALLBACK_DATA Data;

    Start(FALSE);
    Data = ExAllocatePoolWithTag(NonPagedPool, sizeof(*Data), USB_PORT_TAG);
    Data->RefCount = 1;
    USBPORT_ReferenceRootHubCallbackData(Data);
    USBPORT_DereferenceRootHubCallbackData(Data);
    HOST_CHECK(PoolBlocks == 1);
    USBPORT_DereferenceRootHubCallbackData(Data);
    HOST_CHECK(!PoolBlocks);
    USBPORT_ReferenceRootHubCallbackData(NULL);
    USBPORT_DereferenceRootHubCallbackData(NULL);
}

static VOID TestLeavingUsb2(VOID)
{
    Start(TRUE);
    Register(COMPANION);
    ReleaseHook = DeleteUsb2;
    IsUsb2Leaving = TRUE;
    Tick(COMPANION);
    ReleaseHook = NULL;
    HOST_CHECK_MSG(Usb2Fdo.DeviceExtension != &Deleted || !(Deleted.Flags & USBPORT_FLAG_RH_INIT_CALLBACK),
                   "a deleted controller is asked to start its root hub");
}

/* The callback is told once, a hub that has gone is not told, a second registration is told again */
static VOID TestRegistration(VOID)
{
    Start(FALSE);
    Tick(COMPANION);
    HOST_CHECK(!Wakes[COMPANION]);
    Register(COMPANION);
    HOST_CHECK(QueryHubInterface(&RootHubPdo).RootHubInitNotification(&RootHubPdo, NULL, NULL) == STATUS_SUCCESS);
    RunThread(COMPANION);
    HOST_CHECK(!Started[COMPANION]);
    Register(COMPANION);
    RunThread(COMPANION);
    HOST_CHECK(Started[COMPANION] == 1);
    Register(COMPANION);
    RunThread(COMPANION);
    HOST_CHECK(Started[COMPANION] == 2);
    Register(COMPANION);
    Wakes[COMPANION] = 0;
    Controller.Extension.Flags &= ~USBPORT_FLAG_RH_INIT_CALLBACK;
    Tick(COMPANION);
    RunThread(COMPANION);
    HOST_CHECK(Started[COMPANION] == 3);
    Controller.Extension.RootHubCallbackData = NULL;
    Tick(COMPANION);
    HOST_CHECK(!Wakes[COMPANION]);
}

static VOID TestList(VOID)
{
    static const struct
    {
        ULONG Bus, Device, Function, Flags;
    } Places[] =
    {
        { 0, 29, 2, USBPORT_FLAG_COMPANION_HC },
        { 0, 29, 0, USBPORT_FLAG_COMPANION_HC },
        { 0, 28, 1, USBPORT_FLAG_COMPANION_HC },
        { 1, 29, 1, USBPORT_FLAG_COMPANION_HC },
        { 0, 29, 3, 0 },
        { 0, 29, 1, USBPORT_FLAG_COMPANION_HC },
    };
    static const ULONG Order[] = { 1, 5, 0 };
    static USBPORT_DEVICE_EXTENSION Extensions[RTL_NUMBER_OF(Places)];
    static DEVICE_OBJECT Devices[RTL_NUMBER_OF(Places)], Pdos[RTL_NUMBER_OF(Places)];
    PDEVICE_RELATIONS List;
    ULONG i, Mode;

    Start(TRUE);
    USBPORT_RemoveUSBxFdo(&Fdo);
    HOST_CHECK(!(Controller.Extension.Flags & USBPORT_FLAG_REGISTERED_FDO) && !Controller.Extension.ControllerLink.Flink);
    Usb2.Extension.PciDeviceNumber = 29;
    Usb2.Extension.PciFunctionNumber = 7;
    HOST_CHECK(!USBPORT_FindCompanionControllers(&Usb2Fdo, TRUE, TRUE) && !PoolBlocks && !References);
    for (i = 0; i < RTL_NUMBER_OF(Places); i++)
    {
        memset(&Extensions[i], 0, sizeof(Extensions[i]));
        Extensions[i].BusNumber = Places[i].Bus;
        Extensions[i].PciDeviceNumber = Places[i].Device;
        Extensions[i].PciFunctionNumber = Places[i].Function;
        Extensions[i].Flags = Places[i].Flags;
        Extensions[i].CommonExtension.SelfDevice = &Devices[i];
        Extensions[i].CommonExtension.LowerPdoDevice = &Pdos[i];
        Devices[i].DeviceExtension = &Extensions[i];
        USBPORT_AddUSB1Fdo(&Devices[i]);
        HOST_CHECK(Extensions[i].Flags == (Places[i].Flags | USBPORT_FLAG_REGISTERED_FDO));
        HOST_CHECK(!USBPORT_FindUSB2Controller(&Devices[i]) == (Places[i].Bus != 0 || Places[i].Device != 29));
    }
    for (Mode = 0; Mode < 4; Mode++)
    {
        List = USBPORT_FindCompanionControllers(&Usb2Fdo, Mode & 1, Mode & 2);
        HOST_CHECK(List && List->Count == RTL_NUMBER_OF(Order) && References == (Mode & 1 ? RTL_NUMBER_OF(Order) : 0));
        for (i = 0; List && i < List->Count && i < RTL_NUMBER_OF(Order); i++)
            HOST_CHECK_MSG(List->Objects[i] == (Mode & 2 ? &Devices[Order[i]] : &Pdos[Order[i]]), "mode %u: place %u is wrong",
                           (unsigned)Mode, (unsigned)i);
        if (List)
            ExFreePoolWithTag(List, USB_PORT_TAG);
        HOST_CHECK(!PoolBlocks);
        References = 0;
    }
    HostPoolFailAfter = 0;
    HOST_CHECK(!USBPORT_FindCompanionControllers(&Usb2Fdo, TRUE, TRUE) && !References && !PoolBlocks);
    HostPoolFailAfter = -1;
}

/* Without memory for the list of companions their own timers start them */
static VOID TestNoMemory(VOID)
{
    Start(TRUE);
    Register(COMPANION);
    Tick(COMPANION);
    HostPoolFailAfter = 0;
    if (setjmp(Endless))
        return;
    RunThread(USB2);
    HostPoolFailAfter = -1;
    Tick(COMPANION);
    RunThread(COMPANION);
    HOST_CHECK(Started[COMPANION] == 1 && Chirps == 1 && !PoolBlocks);
}

int main(void)
{
    TestList();
    TestRegistration();
    TestMissingUsb2();
    TestSleepingUsb2();
    TestRelease();
    TestCallbackData();
    TestLeavingUsb2();
    TestNoMemory();
    TestLateThread();
    TestOrders();
    TestStopWhileWaiting();
    return HOST_CHECK_DONE();
}
