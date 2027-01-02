/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Requests that wait for a device to wake the system: what is told in which order, and every race on their way
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "aml_host.h"

#define DONE        0x01
#define SIGNAL_OFF  0x30
#define SIGNAL_ON   0x31
#define EVENT_OFF   0x40
#define EVENT_ON    0x41
#define MASK_OFF    0x50
#define MASK_ON     0x51

typedef struct _TEST_DEVICE
{
    BUS_DEVICE Device;
    DEVICE_OBJECT Object;
    BOOLEAN Enabled, Status, Dark;
} TEST_DEVICE;

typedef struct _REQUEST
{
    IRP Irp;
    IO_STACK_LOCATION Stack[2];
    ULONG Completed;
} REQUEST;

static TEST_DEVICE Devices[12];
static ULONG Used, Prepared;
static BOOLEAN PrepareFails;
static VOID (*DuringSwitch)(BOOLEAN Enable);

static int LbpNotify(AML_CONTEXT *Context, AML_NODE *Node, uint64_t Code) { return 1; }
static ULONG Reports;
static SYSTEM_POWER_STATE Reported;
VOID NTAPI PopReportWake(SYSTEM_POWER_STATE State) { HOST_CHECK(KeGetCurrentIrql() == DISPATCH_LEVEL); ++Reports; Reported = max(Reported, State); }
AML_NODE *LbpFirmwareRoot(VOID) { HOST_CHECK(LbpAmlOwned()); return LbpNamespace; }
PBUS_DEVICE LbpOurDevice(PDEVICE_OBJECT Object) { return Object ? Object->DeviceExtension : NULL; }
BOOLEAN LbpSleepOffered(SYSTEM_POWER_STATE State) { return State != PowerSystemSleeping2; }

static VOID
Note(ULONG Code)
{
    uint64_t *Order = &Firmware("\\ORD")->Value.Number, Old = __atomic_load_n(Order, __ATOMIC_SEQ_CST);

    while (!__atomic_compare_exchange_n(Order, &Old, (Old << 8) | Code, FALSE, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST))
        ;
}

static ULONGLONG
Order(VOID)
{
    return __atomic_exchange_n(&Firmware("\\ORD")->Value.Number, 0, __ATOMIC_SEQ_CST);
}

BOOLEAN
LbpWakeEventExists(AML_NODE *GpeDevice, USHORT Gpe)
{
    HOST_CHECK(LbpAmlOwned());
    return GpeDevice ? GpeDevice == Firmware("\\_GPE.GPEB") && Gpe == 2 : Gpe == 0x0D || Gpe == 0x0E;
}

BOOLEAN
LbpPrepareWakeEvent(AML_NODE *GpeDevice, USHORT Gpe, AML_NODE *Node)
{
    ULONG I;

    /* This waits for the notifications in progress, and those take the lock of their device */
    HOST_CHECK(!LbpAmlOwned() && KeGetCurrentIrql() == PASSIVE_LEVEL);
    for (I = 0; I < Used; ++I)
        HOST_CHECK(Devices[I].Device.Lock.OwnerThread != KeGetCurrentThread());
    HOST_CHECK(!Node == (Gpe == 0x0D));
    ++Prepared;
    return !PrepareFails;
}

VOID
LbpSwitchWakeEvent(AML_NODE *GpeDevice, USHORT Gpe, BOOLEAN Enable)
{
    HOST_CHECK(!LbpAmlOwned() && Gpe == 0x0E);
    Note(Enable ? EVENT_ON : EVENT_OFF);
}

VOID
LbpMaskWakeEvent(AML_NODE *GpeDevice, USHORT Gpe, BOOLEAN Enable)
{
    Note(Enable ? MASK_ON : MASK_OFF);
}

VOID
LbpSwitchSignal(PBUS_DEVICE Device, BOOLEAN Enable, BOOLEAN Clear)
{
    TEST_DEVICE *Test = CONTAINING_RECORD(Device, TEST_DEVICE, Device);
    VOID (*Hook)(BOOLEAN) = DuringSwitch;

    HOST_CHECK(Device->Pci && Device->Lock.OwnerThread == KeGetCurrentThread());
    HOST_CHECK(Test->Enabled != Enable);
    Test->Enabled = Enable;
    if (Clear)
        Test->Status = FALSE;
    Note(Enable ? SIGNAL_ON : SIGNAL_OFF);
    DuringSwitch = NULL;
    if (Hook)
        Hook(Enable);
}

BOOLEAN
LbpTakeSignal(PBUS_DEVICE Device, BOOLEAN Named)
{
    TEST_DEVICE *Test = CONTAINING_RECORD(Device, TEST_DEVICE, Device);
    BOOLEAN Status = Test->Status;

    HOST_CHECK(Device->Pci && Device->Lock.OwnerThread == KeGetCurrentThread());
    if (Test->Dark || !Device->PowerAbility)
        return Named;
    Test->Status = FALSE;
    return Status;
}

#include "wake_integer.h"
#include "ntos/bus/wake.c"

static PBUS_DEVICE
Create(PCSTR Path)
{
    TEST_DEVICE *Test = &Devices[Used++];
    PBUS_DEVICE Device = &Test->Device;

    HOST_CHECK(Used <= RTL_NUMBER_OF(Devices));
    Test->Object.DeviceExtension = Device;
    Device->Self = &Test->Object;
    Device->Parent = &Bus;
    Device->Node = Path ? Firmware(Path) : NULL;
    Device->PowerState = PowerDeviceD0;
    KeInitializeMutex(&Device->Lock, 0);
    IoInitializeRemoveLock(&Device->RemoveLock, BUS_TAG, 0, 0);
    LbpCreateWake(Device);
    return Device;
}

static PBUS_DEVICE
CreateFunction(PBUS_DEVICE Root, PBUS_DEVICE Bridge, USHORT Ability)
{
    PBUS_DEVICE Device = Create(NULL);

    Device->Pci = TRUE;
    Device->Parent = Root;
    Device->Bridge = Bridge;
    Device->PowerAbility = Ability;
    return Device;
}

static NTSTATUS NTAPI
Completed(PDEVICE_OBJECT Object, PIRP Irp, PVOID Context)
{
    REQUEST *Request = Context;

    HOST_CHECK(KeGetCurrentIrql() == PASSIVE_LEVEL && !LbpAmlOwned());
    ++Request->Completed;
    Note(DONE);
    return STATUS_SUCCESS;
}

static VOID
Prepare(REQUEST *Request, PBUS_DEVICE Device, SYSTEM_POWER_STATE State)
{
    PIO_STACK_LOCATION Stack = Request->Stack;

    RtlZeroMemory(Request, sizeof(*Request));
    Request->Irp.Type = IO_TYPE_IRP;
    Request->Irp.StackCount = 1;
    Request->Irp.CurrentLocation = 1;
    Request->Irp.Tail.Overlay.CurrentStackLocation = Stack;
    Request->Irp.IoStatus.Status = STATUS_NOT_SUPPORTED;
    Stack->DeviceObject = Device->Self;
    Stack->Parameters.WaitWake.PowerState = State;
    Stack->CompletionRoutine = Completed;
    Stack->Context = Request;
    Stack->Control = SL_INVOKE_ON_SUCCESS | SL_INVOKE_ON_ERROR | SL_INVOKE_ON_CANCEL;
}

/* As LbpDispatch does it */
static NTSTATUS
Send(REQUEST *Request, PBUS_DEVICE Device)
{
    NTSTATUS Status = IoAcquireRemoveLock(&Device->RemoveLock, &Request->Irp);

    HOST_CHECK(NT_SUCCESS(Status));
    Status = LbpWaitWake(Device, &Request->Irp);
    if (Status != STATUS_PENDING)
        IoReleaseRemoveLock(&Device->RemoveLock, &Request->Irp);
    return Status;
}

static NTSTATUS
Wait(REQUEST *Request, PBUS_DEVICE Device, SYSTEM_POWER_STATE State)
{
    Prepare(Request, Device, State);
    return Send(Request, Device);
}

static NTSTATUS
Result(REQUEST *Request)
{
    HOST_CHECK(Request->Completed <= 1);
    return Request->Completed ? Request->Irp.IoStatus.Status : STATUS_PENDING;
}

static VOID
Idle(PBUS_DEVICE Device)
{
    HOST_CHECK(IsListEmpty(&Device->Wake.Irps) && IsListEmpty(&Device->Wake.Ended) && IsListEmpty(&Device->Wake.Sleeper));
    HOST_CHECK(!Device->Wake.Armed && !Device->Wake.Queued && !Device->Wake.Signalled && !Device->Wake.Sleeping);
    HOST_CHECK(Device->RemoveLock.Common.IoCount == 1 && !Device->Wake.Power);
    HOST_CHECK(!CONTAINING_RECORD(Device, TEST_DEVICE, Device)->Enabled);
    HOST_CHECK(IsListEmpty(&LbpArmed) && IsListEmpty(&LbpSleepers) && !Order());
}

/* The first request arms the device, the last one disarms it, and nobody hears of the end before that */
static VOID
TestRequests(PBUS_DEVICE Device, ULONG On, ULONG Off, ULONG Woken)
{
    REQUEST First, Second;

    HOST_CHECK(Wait(&First, Device, PowerSystemSleeping1) == STATUS_PENDING && Order() == On);
    HOST_CHECK(Wait(&Second, Device, PowerSystemWorking) == STATUS_PENDING && !Order());
    HOST_CHECK(IoCancelIrp(&First.Irp) && !First.Completed);
    HostRunWorkItems();
    HOST_CHECK(Result(&First) == STATUS_CANCELLED && !Second.Completed && Order() == DONE);
    HOST_CHECK(IoCancelIrp(&Second.Irp));
    HostRunWorkItems();
    HOST_CHECK(Result(&Second) == STATUS_CANCELLED && Order() == (((ULONGLONG)Off << 8) | DONE));
    HOST_CHECK(!Reports);
    Idle(Device);

    HOST_CHECK(Wait(&First, Device, PowerSystemWorking) == STATUS_PENDING);
    HOST_CHECK(Wait(&Second, Device, PowerSystemSleeping1) == STATUS_PENDING && Order() == On);
    LbpSignalWake(Device);
    HOST_CHECK(!First.Completed && !Second.Completed && !Order());
    LbpSignalWake(Device);
    HostRunWorkItems();
    HOST_CHECK(Result(&First) == STATUS_SUCCESS && Result(&Second) == STATUS_SUCCESS);
    HOST_CHECK(Order() == (((ULONGLONG)Woken << 16) | (DONE << 8) | DONE));
    LbpSignalWake(Device);
    HostRunWorkItems();
    HOST_CHECK(Reports == 2 && Reported == PowerSystemSleeping1);
    Reports = 0;
    Reported = PowerSystemUnspecified;
    Idle(Device);
}

static VOID
TestRefusals(PBUS_DEVICE Device, PBUS_DEVICE Plain)
{
    REQUEST Request;
    KIRQL Irql;

    HOST_CHECK(Wait(&Request, Device, PowerSystemHibernate) == STATUS_INVALID_DEVICE_STATE);
    HOST_CHECK(Wait(&Request, Plain, PowerSystemWorking) == STATUS_NOT_IMPLEMENTED);
    Idle(Device);
    Idle(Plain);

    /* Above PASSIVE_LEVEL the answer comes later */
    KeRaiseIrql(DISPATCH_LEVEL, &Irql);
    HOST_CHECK(Wait(&Request, Plain, PowerSystemWorking) == STATUS_PENDING);
    KeLowerIrql(Irql);
    HOST_CHECK(!Request.Completed);
    HostRunWorkItems();
    HOST_CHECK(Result(&Request) == STATUS_NOT_IMPLEMENTED && Order() == DONE);
    Idle(Plain);
    KeRaiseIrql(DISPATCH_LEVEL, &Irql);
    HOST_CHECK(Wait(&Request, Device, PowerSystemSleeping3) == STATUS_PENDING);
    KeLowerIrql(Irql);
    HOST_CHECK(!Order());
    HostRunWorkItems();
    HOST_CHECK(!Request.Completed && Order() == 0xC3);
    HOST_CHECK(IoCancelIrp(&Request.Irp));
    HostRunWorkItems();
    HOST_CHECK(Result(&Request) == STATUS_CANCELLED && Order() == 0x8301);
    Idle(Device);
}

static VOID
TestCancel(PBUS_DEVICE Device)
{
    REQUEST Request, Other;
    PDRIVER_CANCEL Routine;
    KIRQL Irql;

    /* Cancelled before it arrives: nothing is ever armed */
    Prepare(&Request, Device, PowerSystemSleeping3);
    Request.Irp.Cancel = TRUE;
    HOST_CHECK(Send(&Request, Device) == STATUS_PENDING);
    HostRunWorkItems();
    HOST_CHECK(Result(&Request) == STATUS_CANCELLED && Order() == DONE);
    Idle(Device);

    /* The signal finds a request whose cancel routine is about to run: that one ends it, and only once */
    HOST_CHECK(Wait(&Request, Device, PowerSystemSleeping3) == STATUS_PENDING);
    HOST_CHECK(Wait(&Other, Device, PowerSystemSleeping3) == STATUS_PENDING && Order() == 0xC3);
    Request.Irp.Cancel = TRUE;
    Routine = IoSetCancelRoutine(&Request.Irp, NULL);
    HOST_CHECK(Routine != NULL);
    LbpSignalWake(Device);
    HostRunWorkItems();
    HOST_CHECK(Result(&Other) == STATUS_SUCCESS && !Request.Completed && Order() == DONE);
    LbpStopWake(Device);
    HostRunWorkItems();
    HOST_CHECK(!Request.Completed && !Order());
    IoAcquireCancelSpinLock(&Irql);
    Request.Irp.CancelIrql = Irql;
    Routine(Device->Self, &Request.Irp);
    HOST_CHECK(KeGetCurrentIrql() == PASSIVE_LEVEL);
    HostRunWorkItems();
    HOST_CHECK(Result(&Request) == STATUS_CANCELLED && Order() == 0x8301);
    LbpStartWake(Device);
    Idle(Device);

    /* One request ends and another arrives before the firmware is told: it goes on waiting for the device */
    HOST_CHECK(Wait(&Request, Device, PowerSystemSleeping3) == STATUS_PENDING && Order() == 0xC3);
    LbpSignalWake(Device);
    HOST_CHECK(Wait(&Other, Device, PowerSystemSleeping3) == STATUS_PENDING && !Order());
    HostRunWorkItems();
    HOST_CHECK(Result(&Request) == STATUS_SUCCESS && !Other.Completed && Order() == DONE && Device->Wake.Armed);
    HOST_CHECK(IoCancelIrp(&Other.Irp));
    HostRunWorkItems();
    HOST_CHECK(Result(&Other) == STATUS_CANCELLED && Order() == 0x8301);
    Idle(Device);
}

static VOID
TestRemoval(PBUS_DEVICE Device)
{
    REQUEST First, Second;

    HOST_CHECK(Wait(&First, Device, PowerSystemSleeping3) == STATUS_PENDING);
    HOST_CHECK(Wait(&Second, Device, PowerSystemSleeping3) == STATUS_PENDING && Order() == 0xC3);
    LbpStopWake(Device);
    HOST_CHECK(Device->RemoveLock.Common.IoCount == 3);
    HostRunWorkItems();
    HOST_CHECK(Result(&First) == STATUS_NO_SUCH_DEVICE && Result(&Second) == STATUS_NO_SUCH_DEVICE && Order() == 0x830101);
    HOST_CHECK(Wait(&First, Device, PowerSystemSleeping3) == STATUS_NO_SUCH_DEVICE);
    Idle(Device);
    LbpStartWake(Device);
    HOST_CHECK(Wait(&First, Device, PowerSystemSleeping3) == STATUS_PENDING && IoCancelIrp(&First.Irp));
    HostRunWorkItems();
    HOST_CHECK(Result(&First) == STATUS_CANCELLED && Order() == 0xC38301);
    Idle(Device);
}

static VOID
TestEvents(PBUS_DEVICE Device, PBUS_DEVICE Function)
{
    REQUEST Request;

    /* An event that cannot be used: the firmware is all an ACPI device has, a function still has its signal */
    Device->Wake.Prepared = FALSE;
    Prepared = 0;
    PrepareFails = TRUE;
    HOST_CHECK(Wait(&Request, Device, PowerSystemWorking) == STATUS_ACPI_INVALID_DATA && Prepared == 1);
    Idle(Device);
    HOST_CHECK(Wait(&Request, Function, PowerSystemSleeping3) == STATUS_PENDING && Prepared == 2 && !Function->Wake.Source);
    HOST_CHECK(IoCancelIrp(&Request.Irp));
    HostRunWorkItems();
    HOST_CHECK(Result(&Request) == STATUS_CANCELLED && Order() == 0x313001);
    Idle(Function);
    PrepareFails = FALSE;
    HOST_CHECK(Wait(&Request, Device, PowerSystemWorking) == STATUS_PENDING && Prepared == 3 && IoCancelIrp(&Request.Irp));
    HostRunWorkItems();
    HOST_CHECK(Wait(&Request, Device, PowerSystemWorking) == STATUS_PENDING && Prepared == 3 && IoCancelIrp(&Request.Irp));
    HostRunWorkItems();
    (void)Order();
    Idle(Device);
}

static PBUS_DEVICE Racing, Notified;
static REQUEST Late;
static PEER Peer;

static NTSTATUS SignalPeer(PVOID Context) { LbpSignalWake(Context); return STATUS_SUCCESS; }
static NTSTATUS WaitPeer(PVOID Context) { return Wait(&Late, Context, PowerSystemSleeping3); }

static VOID
SignalDuringSwitch(BOOLEAN Enable)
{
    HOST_CHECK(Enable);
    StartPeer(&Peer, SignalPeer, Notified);
    HOST_CHECK(!Peer.Done);
}

static VOID
RemoveDuringSwitch(BOOLEAN Enable)
{
    HOST_CHECK(Enable);
    LbpStopWake(Racing);
}

static VOID
WaitDuringSwitch(BOOLEAN Enable)
{
    HOST_CHECK(!Enable);
    StartPeer(&Peer, WaitPeer, Racing);
    HOST_CHECK(!Peer.Done);
}

/* Host is the device of the ACPI bus above Port, which First and Second are behind */
static VOID
TestFunctions(PBUS_DEVICE Host, PBUS_DEVICE Port, PBUS_DEVICE First, PBUS_DEVICE Second)
{
    TEST_DEVICE *One = CONTAINING_RECORD(First, TEST_DEVICE, Device), *Two = CONTAINING_RECORD(Second, TEST_DEVICE, Device);
    REQUEST Request, Other;

    HOST_CHECK(LbpAbove(First) == Port && LbpAbove(Port) == Host && !LbpAbove(Host));
    HOST_CHECK(Wait(&Request, First, PowerSystemWorking) == STATUS_INVALID_DEVICE_REQUEST);
    HOST_CHECK(Wait(&Request, Port, PowerSystemSleeping3) == STATUS_INVALID_DEVICE_STATE);
    One->Status = TRUE;
    HOST_CHECK(Wait(&Request, First, PowerSystemSleeping3) == STATUS_PENDING && Order() == SIGNAL_ON && !One->Status);
    HOST_CHECK(First->Wake.Source == Host);
    HOST_CHECK(Wait(&Other, First, PowerSystemSleeping3) == STATUS_DEVICE_BUSY && !Order());
    HOST_CHECK(Wait(&Other, Second, PowerSystemSleeping3) == STATUS_PENDING && Order() == SIGNAL_ON);

    /* Only the function that did signal has ended the sleep */
    LbpSignalWake(Host);
    LbpSignalWake(First);
    LbpCheckSignal(First, FALSE);
    HostRunWorkItems();
    HOST_CHECK(!Request.Completed && !Other.Completed && !Order());
    Two->Status = TRUE;
    LbpSignalWake(Host);
    HostRunWorkItems();
    HOST_CHECK(!Request.Completed && Result(&Other) == STATUS_SUCCESS && Order() == 0x3001 && !Two->Status);
    HOST_CHECK(First->Wake.Armed && !Second->Wake.Armed && Host->RemoveLock.Common.IoCount == 1);

    /* Without power it cannot answer: it counts when the firmware names it, not when it names a bridge */
    One->Dark = TRUE;
    LbpSignalWake(Port);
    HostRunWorkItems();
    HOST_CHECK(!Request.Completed);
    LbpSignalWake(First);
    HostRunWorkItems();
    HOST_CHECK(Result(&Request) == STATUS_SUCCESS && Order() == 0x3001);
    One->Dark = FALSE;
    Idle(First);

    /* A function that is going away does not stop the walk */
    HOST_CHECK(Wait(&Request, First, PowerSystemSleeping3) == STATUS_PENDING);
    HOST_CHECK(Wait(&Other, Second, PowerSystemSleeping3) == STATUS_PENDING);
    One->Status = Two->Status = TRUE;
    First->RemoveLock.Common.Removed = TRUE;
    LbpSignalWake(Host);
    HostRunWorkItems();
    HOST_CHECK(!Request.Completed && Result(&Other) == STATUS_SUCCESS);
    First->RemoveLock.Common.Removed = FALSE;
    LbpCheckSignal(First, FALSE);
    HostRunWorkItems();
    HOST_CHECK(Result(&Request) == STATUS_SUCCESS && Order() == 0x313130013001);
    Idle(First);
    Idle(Second);

    /* A notification in the middle of arming waits for the end of it, and finds no signal from before */
    One->Status = TRUE;
    Notified = Host;
    DuringSwitch = SignalDuringSwitch;
    HOST_CHECK(Wait(&Request, First, PowerSystemSleeping3) == STATUS_PENDING);
    HOST_CHECK(JoinPeer(&Peer) == STATUS_SUCCESS && !Request.Completed && Order() == SIGNAL_ON);

    /* A request that comes while the last one is being disarmed arms the function again */
    Racing = First;
    DuringSwitch = WaitDuringSwitch;
    HOST_CHECK(IoCancelIrp(&Request.Irp));
    HostRunWorkItems();
    HOST_CHECK(JoinPeer(&Peer) == STATUS_PENDING);
    HOST_CHECK(Result(&Request) == STATUS_CANCELLED && !Late.Completed && One->Enabled && First->Wake.Armed);
    HOST_CHECK(IoCancelIrp(&Late.Irp));
    HostRunWorkItems();
    HOST_CHECK(Result(&Late) == STATUS_CANCELLED);
    (void)Order();
    Idle(First);

    /* Removed while it is being armed */
    DuringSwitch = RemoveDuringSwitch;
    HOST_CHECK(Wait(&Request, First, PowerSystemSleeping3) == STATUS_PENDING && !Request.Completed);
    HostRunWorkItems();
    HOST_CHECK(Result(&Request) == STATUS_NO_SUCH_DEVICE && Order() == 0x313001);
    LbpStartWake(First);
    Idle(First);
}

/* Deep ends S3, Light only S1; the functions rely on the event of Host */
static VOID
TestSleep(PBUS_DEVICE Deep, PBUS_DEVICE Light, PBUS_DEVICE Host, PBUS_DEVICE First, PBUS_DEVICE Second)
{
    REQUEST Requests[4];
    ULONG I;

    LbpArmSleep(PowerSystemSleeping3);
    LbpDisarmSleep();
    Idle(Deep);

    HOST_CHECK(Wait(&Requests[0], Deep, PowerSystemSleeping3) == STATUS_PENDING);
    HOST_CHECK(Wait(&Requests[1], Light, PowerSystemSleeping1) == STATUS_PENDING && Order() == 0xC341C3);
    Deep->PowerState = PowerDeviceD3;
    LbpArmSleep(PowerSystemSleeping3);
    HOST_CHECK(Order() == 0x1151DB98 && Firmware("\\_SB.PWRW")->PowerUsers == 1);
    LbpDisarmSleep();
    HOST_CHECK(Order() == 0x50C310C3 && !Firmware("\\_SB.PWRW")->PowerUsers);
    LbpArmSleep(PowerSystemSleeping1);
    HOST_CHECK(Order() == 0x1151CB51C8);
    /* Both signal before the bus is through with the wake-up */
    LbpSignalWake(Deep);
    LbpSignalWake(Light);
    HostRunWorkItems();
    HOST_CHECK(Result(&Requests[0]) == STATUS_SUCCESS && Result(&Requests[1]) == STATUS_SUCCESS && Order() == 0x8001804001);
    LbpDisarmSleep();
    HOST_CHECK(Order() == 0x5080105080);
    Idle(Deep);
    Idle(Light);

    /* Nobody waits for a sleep as deep as this one */
    HOST_CHECK(Wait(&Requests[0], Deep, PowerSystemSleeping1) == STATUS_PENDING && Order() == 0xC3);
    LbpArmSleep(PowerSystemSleeping3);
    HOST_CHECK(Order() == 0x9B);

    /* A device goes away in the sleep, its lock is held until the end of it */
    LbpStopWake(Deep);
    HostRunWorkItems();
    HOST_CHECK(Result(&Requests[0]) == STATUS_NO_SUCH_DEVICE && Order() == 0x8301 && Deep->RemoveLock.Common.IoCount == 2);
    LbpDisarmSleep();
    HOST_CHECK(Order() == 0x80);
    LbpStartWake(Deep);
    Idle(Deep);

    /* The power for it fails: the sleep goes on and nothing stays counted */
    Firmware("\\FAIL")->Value.Number = 1;
    HOST_CHECK(Wait(&Requests[0], Deep, PowerSystemSleeping3) == STATUS_PENDING);
    LbpArmSleep(PowerSystemSleeping3);
    HOST_CHECK(Order() == 0xC31151DB && !Deep->Wake.Power && !Firmware("\\_SB.PWRW")->PowerUsers);
    Firmware("\\FAIL")->Value.Number = 0;
    LbpDisarmSleep();
    HOST_CHECK(Order() == 0x50C3 && IoCancelIrp(&Requests[0].Irp));
    HostRunWorkItems();
    HOST_CHECK(Order() == 0x8301);
    Deep->PowerState = PowerDeviceD0;
    Idle(Deep);

    /* The bridge is told once for all the functions behind it, and for the one that waits long enough */
    HOST_CHECK(Wait(&Requests[0], First, PowerSystemSleeping1) == STATUS_PENDING);
    HOST_CHECK(Wait(&Requests[1], Second, PowerSystemHibernate) == STATUS_PENDING && Order() == 0x3131);
    LbpArmSleep(PowerSystemSleeping3);
    HOST_CHECK(Order() == 0x51D8);
    LbpDisarmSleep();
    HOST_CHECK(Order() == 0x5080);
    HOST_CHECK(Wait(&Requests[2], Host, PowerSystemSleeping1) == STATUS_PENDING && Order() == 0xC3);
    LbpArmSleep(PowerSystemHibernate);
    HOST_CHECK(Order() == 0xA051E0 && Host->Wake.Sleeping);
    LbpDisarmSleep();
    HOST_CHECK(Order() == 0x50C3);
    LbpArmSleep(PowerSystemShutdown);
    HOST_CHECK(Order() == 0xA8);
    LbpDisarmSleep();
    HOST_CHECK(Order() == 0xC3);
    for (I = 0; I < 3; ++I)
        HOST_CHECK(IoCancelIrp(&Requests[I].Irp));
    HostRunWorkItems();
    (void)Order();
    Idle(Host);
    Idle(First);
    Idle(Second);
}

/* The power that the device wakes with is switched along with the device, and shared with the sleep */
static VOID
TestPower(PBUS_DEVICE Device)
{
    AML_NODE *Wake = Firmware("\\_SB.PWRW"), *Main = Firmware("\\_SB.PWRD");
    REQUEST Request;

    Device->PowerState = PowerDeviceUnspecified;
    HOST_CHECK(LbpSetPower(Device, PowerDeviceD0, FALSE) == STATUS_SUCCESS && Main->PowerUsers == 1);
    (void)Order();
    HOST_CHECK(Wait(&Request, Device, PowerSystemSleeping3) == STATUS_PENDING && Order() == 0xC3 && !Wake->PowerUsers);
    HOST_CHECK(LbpSetPower(Device, PowerDeviceD3, FALSE) == STATUS_SUCCESS && Order() == 0x11);
    HOST_CHECK(Main->PowerUsers == 1 && Wake->PowerUsers == 1);
    LbpArmSleep(PowerSystemSleeping3);
    HOST_CHECK(Order() == 0x51DB && Wake->PowerUsers == 2);
    LbpDisarmSleep();
    HOST_CHECK(Order() == 0x50C3 && Wake->PowerUsers == 1);
    HOST_CHECK(IoCancelIrp(&Request.Irp));
    HostRunWorkItems();
    HOST_CHECK(Order() == 0x8301 && Wake->PowerUsers == 1);
    HOST_CHECK(LbpSetPower(Device, PowerDeviceD0, FALSE) == STATUS_SUCCESS && Order() == 0x10);
    HOST_CHECK(Main->PowerUsers == 1 && !Wake->PowerUsers);

    /* It fails: the device changes its state without it */
    HOST_CHECK(Wait(&Request, Device, PowerSystemSleeping3) == STATUS_PENDING && Order() == 0xC3);
    Firmware("\\FAIL")->Value.Number = 1;
    HOST_CHECK(LbpSetPower(Device, PowerDeviceD3, FALSE) != STATUS_SUCCESS && Order() == 0x11);
    HOST_CHECK(Device->PowerState == PowerDeviceD0 && Main->PowerUsers == 1 && !Wake->PowerUsers);
    Firmware("\\FAIL")->Value.Number = 0;
    HOST_CHECK(IoCancelIrp(&Request.Irp));
    HostRunWorkItems();
    (void)Order();
    LbpReleasePower(Device);
    HOST_CHECK(!Main->PowerUsers && !Wake->PowerUsers);
    (void)Order();
    Idle(Device);
}

/* A _PRW that makes no sense is no _PRW */
static VOID
TestDescriptions(PBUS_DEVICE Device)
{
    static const PCSTR Broken[] = {"NONE", "NOEV", "BIGE", "ONEE", "TEXT", "STAT", "NUMB", "HALF", "FAIP"};
    AML_NODE *Node = Device->Node;
    DEVICE_CAPABILITIES Caps = {0};
    CHAR Path[] = "\\_SB.FARG";
    ULONG I;

    Device->Node = Firmware(Path);
    LbpQueryPower(Device, &Caps);
    HOST_CHECK(Caps.SystemWake == PowerSystemSleeping3 && Caps.DeviceWake == PowerDeviceD0 && Caps.WakeFromD0);
    for (I = 0; I < RTL_NUMBER_OF(Broken); ++I)
    {
        memcpy(Path + 5, Broken[I], 4);
        Device->Node = Firmware(Path);
        LbpQueryPower(Device, &Caps);
        HOST_CHECK(Caps.SystemWake == PowerSystemUnspecified && Caps.DeviceWake == PowerDeviceUnspecified);
        HOST_CHECK(!Caps.WakeFromD0 && !Caps.WakeFromD1 && !Caps.WakeFromD2 && !Caps.WakeFromD3);
        HOST_CHECK(Caps.DeviceState[PowerSystemSleeping2] == PowerDeviceUnspecified);
        HOST_CHECK(Caps.DeviceState[PowerSystemSleeping3] == PowerDeviceD0 && Caps.DeviceState[PowerSystemHibernate] == PowerDeviceD3);
    }
    Device->Node = Node;
    HOST_CHECK(!Order());
}

int
main(void)
{
    PBUS_DEVICE Deep, Light, Old, Powered, Host, Plain, Port, First, Second;
    static BUS_DEVICE Root;

    LoadFirmware(TEST_AML);
    LbpInitializeWake();
    Deep = Create("\\_SB.DEEP");
    Light = Create("\\_SB.LIGT");
    Old = Create("\\_SB.OLDW");
    Powered = Create("\\_SB.POWR");
    Host = Create("\\_SB.HOST");
    Plain = Create("\\_SB.NONE");
    Root.Fdo = Root.Pci = TRUE;
    Root.Physical = Host->Self;
    Port = CreateFunction(&Root, NULL, 0);
    First = CreateFunction(&Root, Port, 0xC803);
    Second = CreateFunction(&Root, Port, 0x4003);

    LbpAcquireAml();
    LbpResetWake(Deep);
    LbpResetWake(Deep);
    LbpResetWake(Old);
    LbpResetWake(Plain);
    LbpResetWake(First);
    LbpReleaseAml();
    HOST_CHECK(Order() == 0x8020);
    TestRequests(Deep, 0xC3, 0x83, 0x80);
    TestRequests(Light, 0x41C3, 0x8340, 0x8040);
    TestRequests(Old, 0x21, 0x20, 0x20);
    TestRefusals(Deep, Plain);
    TestCancel(Deep);
    TestRemoval(Deep);
    TestEvents(Light, First);
    TestFunctions(Host, Port, First, Second);
    TestSleep(Deep, Light, Host, First, Second);
    TestPower(Powered);
    TestDescriptions(Plain);
    HOST_CHECK(!LbpAmlOwned() && KeGetCurrentIrql() == PASSIVE_LEVEL);
    return HOST_CHECK_DONE();
}
