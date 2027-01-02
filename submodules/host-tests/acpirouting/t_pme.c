/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Drive PCI Express wake interrupts through the PCI PDO and wait/wake queue
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "aml_host.h"

#define EXPRESS 0x80
#define CONTROL (EXPRESS + FIELD_OFFSET(PCI_EXPRESS_CAPABILITY, RootControl))
#define STATUS_REG (EXPRESS + FIELD_OFFSET(PCI_EXPRESS_CAPABILITY, RootStatus))
#define PM_OFFSET (0x50 + FIELD_OFFSET(PCI_PM_CAPABILITY, PMCSR))

typedef struct
{
    BUS_DEVICE Device;
    DEVICE_OBJECT Object;
    UCHAR Config[PCI_EXTENDED_CONFIG_LENGTH];
    BOOLEAN Gone;
} FUNCTION;

typedef struct
{
    IRP Irp;
    IO_STACK_LOCATION Stack[2];
    ULONG Completed;
} REQUEST;

static FUNCTION Port, First, Second, Bridge, Other;
static PKSERVICE_ROUTINE Handler, ErrorHandler;
static PVOID Context;
static PKDPC Queued;
static ULONG Vector, Disconnects, Acks, Clears, Pending, Expected;
static BOOLEAN Fail, Share, FailClear, PendingOnly;
static DEVICE_OBJECT Upper;

#define AER_OFFSET 0x140
#define AER_REG(Member) (AER_OFFSET + FIELD_OFFSET(PCI_EXPRESS_ROOTPORT_AER_CAPABILITY, Member))
#define AER_VALUE(F, Member) (*(PULONG)((F).Config + AER_REG(Member)))
#define DEV_CONTROL(F) (*Word(&(F), EXPRESS + FIELD_OFFSET(PCI_EXPRESS_CAPABILITY, DeviceControl)))
#define DEV_STATUS(F) (*Word(&(F), EXPRESS + FIELD_OFFSET(PCI_EXPRESS_CAPABILITY, DeviceStatus)))
static ULONG AerAccesses;

static BOOLEAN WriteSlot(ULONG Offset, USHORT Value);

static int LbpNotify(AML_CONTEXT *Context, AML_NODE *Node, uint64_t Code) { return 1; }
VOID NTAPI PopReportWake(SYSTEM_POWER_STATE State) { }
AML_NODE *LbpFirmwareRoot(VOID) { return LbpNamespace; }
PBUS_DEVICE LbpOurDevice(PDEVICE_OBJECT Object) { return Object ? Object->DeviceExtension : NULL; }
BOOLEAN LbpSleepOffered(SYSTEM_POWER_STATE State) { return TRUE; }
BOOLEAN LbpWakeEventExists(AML_NODE *Node, USHORT Gpe) { return TRUE; }
BOOLEAN LbpPrepareWakeEvent(AML_NODE *GpeDevice, USHORT Gpe, AML_NODE *Node) { return TRUE; }
VOID LbpSwitchWakeEvent(AML_NODE *Node, USHORT Gpe, BOOLEAN Enable) { }
VOID LbpMaskWakeEvent(AML_NODE *Node, USHORT Gpe, BOOLEAN Enable) { }
BOOLEAN LbpDebuggerPath(PBUS_DEVICE Device) { return FALSE; }
PDEVICE_NODE FASTCALL IopGetDeviceNode(PDEVICE_OBJECT Object) { return NULL; }
NTSTATUS NTAPI IoOpenDeviceRegistryKey(PDEVICE_OBJECT Object, ULONG Type, ACCESS_MASK Access, PHANDLE Key) { return STATUS_OBJECT_NAME_NOT_FOUND; }
NTSTATUS LbpConnectLink(PBUS_DEVICE Device, PCM_RESOURCE_LIST Raw) { return STATUS_SUCCESS; }
NTSTATUS LbpConfigurePci(PBUS_DEVICE Device, PCM_RESOURCE_LIST Raw, PCM_RESOURCE_LIST Translated) { return STATUS_SUCCESS; }
POWER_STATE NTAPI PoSetPowerState(PDEVICE_OBJECT Device, POWER_STATE_TYPE Type, POWER_STATE State) { return State; }

static USHORT *
Word(FUNCTION *Function, ULONG Offset)
{
    return (PUSHORT)(Function->Config + Offset);
}

static ULONG *
RootStatus(VOID)
{
    return (PULONG)(Port.Config + STATUS_REG);
}

BOOLEAN
LbpConfig(PBUS_DEVICE Device, ULONG Offset, PVOID Data, ULONG Size, BOOLEAN Write)
{
    FUNCTION *Function = CONTAINING_RECORD(Device, FUNCTION, Device);
    USHORT *Register = Word(Function, Offset);

    HOST_CHECK(Offset + Size <= sizeof(Function->Config));
    if (Offset >= sizeof(PCI_COMMON_CONFIG))
        ++AerAccesses;
    if (Function->Gone)
    {
        HOST_CHECK(!Write);
        memset(Data, 0xff, Size);
        return TRUE;
    }
    if (!Write)
    {
        memcpy(Data, Register, Size);
        if (Offset == STATUS_REG && PendingOnly && *RootStatus() == 0x20000)
        {
            PendingOnly = FALSE;
            *RootStatus() = Pending;
            Pending = 0;
        }
    }
    else if (Function == &Port && Size == 2 && WriteSlot(Offset, *(PUSHORT)Data))
        return TRUE;
    else if (Offset == AER_REG(RootErrorStatus) || Offset == AER_REG(CorrectableErrorStatus) || Offset == AER_REG(UncorrectableErrorStatus))
    {
        HOST_CHECK(Size == 4);
        HOST_CHECK(!(*(PULONG)Data & ~*(PULONG)Register));
        if (Offset == AER_REG(RootErrorStatus))
            HOST_CHECK(Function == &Port && !(*(PULONG)Data & ~0x7f));
        *(PULONG)Register &= ~*(PULONG)Data;
    }
    else if (Offset == EXPRESS + FIELD_OFFSET(PCI_EXPRESS_CAPABILITY, DeviceStatus))
    {
        HOST_CHECK(Size == 2 && !(*(PUSHORT)Data & ~0xf));
        *Register &= ~*(PUSHORT)Data;
    }
    else if (Offset == STATUS_REG)
    {
        HOST_CHECK(Function == &Port && Size == 4 && *(PULONG)Data == 0x10000);
        HOST_CHECK(Clears == Expected);
        if (Pending)
            ++Expected;
        ++Acks;
        *RootStatus() = PendingOnly ? 0x20000 : Pending;
        if (!PendingOnly)
            Pending = 0;
    }
    else if (Offset == PM_OFFSET)
    {
        USHORT Value = *(PUSHORT)Data;

        HOST_CHECK(Size == 2);
        if (FailClear)
            return FALSE;
        if (Value & *Register & 0x8000)
            ++Clears;
        *Register = (Value & 0x7fff) | (*Register & ~Value & 0x8000);
    }
    else
    {
        if (Offset == CONTROL)
            HOST_CHECK(Function == &Port && Size == 2 && (*(PUSHORT)Data & ~8) == 5);
        memcpy(Register, Data, Size);
    }
    return TRUE;
}

NTSTATUS NTAPI
IoConnectInterrupt(PKINTERRUPT *Interrupt, PKSERVICE_ROUTINE Routine, PVOID Argument, PKSPIN_LOCK Lock, ULONG Number,
                   KIRQL Irql, KIRQL Sync, KINTERRUPT_MODE Mode, BOOLEAN Shared, KAFFINITY Affinity, BOOLEAN Save)
{
    HOST_CHECK(Irql == 6 && Sync == 6 && Affinity == 2 && !Save);
    if (Handler)
    {
        HOST_CHECK(!ErrorHandler && Number == 0x65 && !Shared && Argument == Context);
        ErrorHandler = Routine;
        *Interrupt = (PKINTERRUPT)&ErrorHandler;
        return STATUS_SUCCESS;
    }
    HOST_CHECK(Mode == (Number == 0x60 ? LevelSensitive : Latched));
    if (Fail)
        return STATUS_INSUFFICIENT_RESOURCES;
    Handler = Routine;
    Context = Argument;
    Vector = Number;
    Share = Shared;
    *Interrupt = (PKINTERRUPT)&Handler;
    return STATUS_SUCCESS;
}

VOID NTAPI
IoDisconnectInterrupt(PKINTERRUPT Interrupt)
{
    KIRQL Irql;

    if (Interrupt == (PKINTERRUPT)&ErrorHandler)
    {
        HOST_CHECK(ErrorHandler && !AER_VALUE(Port, RootErrorCommand));
        ErrorHandler = NULL;
        return;
    }
    HOST_CHECK(!ErrorHandler && Handler && Interrupt == (PKINTERRUPT)&Handler);
    KeRaiseIrql(6, &Irql);
    HOST_CHECK(!Handler(Interrupt, Context));
    KeLowerIrql(Irql);
    HOST_CHECK(Port.Gone || !(*Word(&Port, CONTROL) & 8));
    ++Disconnects;
    Handler = NULL;
}

BOOLEAN NTAPI
KeInsertQueueDpc(PRKDPC Dpc, PVOID A, PVOID B)
{
    HOST_CHECK(!Queued || Queued == Dpc);
    if (Queued)
        return FALSE;
    Queued = Dpc;
    Dpc->DpcData = Dpc;
    return TRUE;
}

static VOID
Drain(VOID)
{
    PKDPC Dpc = Queued;

    Queued = NULL;
    if (Dpc && Dpc->DpcData)
        HostRunDpc(Dpc);
}

VOID NTAPI KeFlushQueuedDpcs(VOID) { HOST_CHECK(!Handler); Drain(); }

#include "wake_integer.h"
#include "ntos/bus/pcicap.c"
#include "ntos/bus/message.c"
#include "ntos/bus/wake.c"
#include "ntos/bus/slot.c"
#include "acpi_start.h"

static VOID
Init(FUNCTION *Function, ULONG BusNumber, ULONG Slot, FUNCTION *Above, ULONG Type)
{
    PBUS_DEVICE Device = &Function->Device;

    memset(Function, 0, sizeof(*Function));
    Function->Object.DeviceExtension = Device;
    Device->Self = &Function->Object;
    Device->Parent = &Bus;
    Device->Pci = Device->NativeExpress = Device->NativePme = TRUE;
    Device->BusNumber = BusNumber;
    Device->SlotNumber.u.bits.DeviceNumber = Slot;
    Device->Bridge = Above ? &Above->Device : NULL;
    Device->PowerState = PowerDeviceD0;
    Device->PciConfig.HeaderType = Type == PciExpressRootPort || Type == PciExpressToPciXBridge ? PCI_BRIDGE_TYPE : PCI_DEVICE_TYPE;
    Device->PciConfig.VendorID = 2;
    Device->PciConfig.Status = PCI_STATUS_CAPABILITIES_LIST;
    Device->PciConfig.u.type0.CapabilitiesPtr = 0x50;
    memcpy(Function->Config, &Device->PciConfig, PCI_COMMON_HDR_LENGTH);
    *Word(Function, 0x50) = PCI_CAPABILITY_ID_POWER_MANAGEMENT | (EXPRESS << 8);
    *Word(Function, 0x52) = 0x4803;
    *Word(Function, EXPRESS) = PCI_CAPABILITY_ID_PCI_EXPRESS;
    *Word(Function, EXPRESS + 2) = 2 | (Type << 4) | (2 << 9);
    *Word(Function, CONTROL) = 5;
    KeInitializeMutex(&Device->Lock, 0);
    IoInitializeRemoveLock(&Device->RemoveLock, BUS_TAG, 0, 0);
    LbpCreateWake(Device);
    KeWaitForSingleObject(&Bus.Lock, Executive, KernelMode, FALSE, NULL);
    LbpReadPowerAbility(Device);
    KeReleaseMutex(&Bus.Lock, FALSE);
    *Word(Function, EXPRESS) |= 0xc000;
    *Word(Function, 0xc0) = PCI_CAPABILITY_ID_MSI | 0xd000;
    *Word(Function, 0xc2) = 4;
    *Word(Function, 0xd0) = PCI_CAPABILITY_ID_MSIX;
    *Word(Function, 0xd2) = 3;
    LbpFindMessages(Device);
}

static VOID
Start(ULONG Messages, BOOLEAN Extended)
{
    struct { IRP Irp; IO_STACK_LOCATION Stack[2]; } StartIrp = {0};
    struct { CM_RESOURCE_LIST List; CM_PARTIAL_RESOURCE_DESCRIPTOR Extra[3]; } Raw = {0}, Translated = {0};
    ULONG I, Count = Extended ? Messages : 1;

    Raw.List.Count = 1;
    Raw.List.List->PartialResourceList.Count = Count;
    for (I = 0; I < Count; ++I)
    {
        PCM_PARTIAL_RESOURCE_DESCRIPTOR Resource = &Raw.List.List->PartialResourceList.PartialDescriptors[I];

        Resource->Type = CmResourceTypeInterrupt;
        Resource->ShareDisposition = Messages ? CmResourceShareDeviceExclusive : CmResourceShareShared;
        Resource->Flags = Messages ? CM_RESOURCE_INTERRUPT_MESSAGE | CM_RESOURCE_INTERRUPT_LATCHED : 0;
        Resource->u.MessageInterrupt.Raw.MessageCount = Extended ? 1 : Messages;
    }
    Translated = Raw;
    for (I = 0; I < Count; ++I)
    {
        PCM_PARTIAL_RESOURCE_DESCRIPTOR Resource = &Translated.List.List->PartialResourceList.PartialDescriptors[I];

        Resource->u.Interrupt.Vector = Messages ? 0x64 + I : 0x60;
        Resource->u.Interrupt.Affinity = 2;
        Resource->u.Interrupt.Level = 6;
    }
    Port.Device.Messages.Active = Messages;
    Port.Device.Messages.Extended = Extended;
    StartIrp.Irp.StackCount = StartIrp.Irp.CurrentLocation = 1;
    StartIrp.Irp.Tail.Overlay.CurrentStackLocation = StartIrp.Stack;
    StartIrp.Stack->Parameters.StartDevice.AllocatedResources = &Raw.List;
    StartIrp.Stack->Parameters.StartDevice.AllocatedResourcesTranslated = &Translated.List;
    HOST_CHECK(LbpStart(&Port.Device, &StartIrp.Irp) == STATUS_SUCCESS);
    HOST_CHECK(Raw.List.List->PartialResourceList.Count == Count);
}

static NTSTATUS NTAPI
Completed(PDEVICE_OBJECT Object, PIRP Irp, PVOID Argument)
{
    REQUEST *Request = Argument;

    HOST_CHECK(KeGetCurrentIrql() == PASSIVE_LEVEL && !Request->Completed);
    ++Request->Completed;
    return STATUS_SUCCESS;
}

static NTSTATUS
Submit(FUNCTION *Function, REQUEST *Request, SYSTEM_POWER_STATE State)
{
    PBUS_DEVICE Device = &Function->Device;
    PIRP Irp = &Request->Irp;
    NTSTATUS Status;

    memset(Request, 0, sizeof(*Request));
    Irp->Type = IO_TYPE_IRP;
    Irp->StackCount = Irp->CurrentLocation = 1;
    Irp->Tail.Overlay.CurrentStackLocation = Request->Stack;
    Request->Stack->DeviceObject = Device->Self;
    Request->Stack->Parameters.WaitWake.PowerState = State;
    Request->Stack->CompletionRoutine = Completed;
    Request->Stack->Context = Request;
    Request->Stack->Control = SL_INVOKE_ON_SUCCESS | SL_INVOKE_ON_ERROR | SL_INVOKE_ON_CANCEL;
    HOST_CHECK(IoAcquireRemoveLock(&Device->RemoveLock, Irp) == STATUS_SUCCESS);
    Status = LbpWaitWake(Device, Irp);
    if (Status != STATUS_PENDING)
        IoReleaseRemoveLock(&Device->RemoveLock, Irp);
    return Status;
}

static VOID
Arm(FUNCTION *Function, REQUEST *Request, SYSTEM_POWER_STATE State)
{
    HOST_CHECK(Submit(Function, Request, State) == STATUS_PENDING);
    HOST_CHECK(*Word(Function, PM_OFFSET) & 0x100);
}

static BOOLEAN
Interrupt(ULONG Status, ULONG ClearCount)
{
    BOOLEAN Result;
    KIRQL Irql;

    *RootStatus() = Status;
    Expected = Clears + ClearCount;
    KeRaiseIrql(6, &Irql);
    Result = Handler((PKINTERRUPT)&Handler, Context);
    KeLowerIrql(Irql);
    return Result;
}

static VOID
Stop(VOID)
{
    LbpStopWake(&Port.Device);
    Drain();
    HostRunWorkItems();
    HOST_CHECK(!Handler && !ErrorHandler && !Queued);
    HOST_CHECK(Port.Device.RemoveLock.Common.IoCount == 1);
    HOST_CHECK(IsListEmpty(&LbpArmed));
}

static VOID
TestRoutes(VOID)
{
    REQUEST Request;

    for (ULONG I = 0; I < 3; ++I)
    {
        Init(&Port, 0, 4, NULL, PciExpressRootPort);
        Start(I ? 4 : 0, I == 2);
        HOST_CHECK(Handler && Share == !I && Vector == (I ? 0x66 : 0x60));
        if (!Handler)
            continue;
        Arm(&First, &Request, PowerSystemSleeping3);
        HOST_CHECK(!Interrupt(0x20000, 0));
        *Word(&First, PM_OFFSET) |= 0x8000;
        HOST_CHECK(Interrupt(0x10100, 1));
        HOST_CHECK(!Request.Completed && Queued);
        Drain();
        HOST_CHECK(!Request.Completed);
        HostRunWorkItems();
        HOST_CHECK(Request.Completed == 1 && Request.Irp.IoStatus.Status == STATUS_SUCCESS);
        HOST_CHECK(!*Word(&First, PM_OFFSET));
        Stop();
    }
    Init(&Port, 0, 4, NULL, PciExpressRootPort);
    Port.Device.NativePme = FALSE;
    Start(0, FALSE);
    HOST_CHECK(!Handler && *Word(&Port, CONTROL) == 5);
    Init(&Port, 0, 4, NULL, PciExpressRootPort);
    Fail = TRUE;
    Start(0, FALSE);
    Fail = FALSE;
    HOST_CHECK(!Handler && *Word(&Port, CONTROL) == 5);
    Init(&Port, 0, 4, NULL, PciExpressRootPort);
    Port.Object.AttachedDevice = &Upper;
    HOST_CHECK(!LbpMessageLimit(&Port.Device));
    *Word(&Port, CONTROL) = 13;
    Start(4, TRUE);
    HOST_CHECK(!Handler && *Word(&Port, CONTROL) == 13);
    Init(&Port, 0, 4, NULL, PciExpressRootPort);
    Start(2, TRUE);
    HOST_CHECK(!Handler && *Word(&Port, CONTROL) == 5);
}

static VOID
TestBridge(VOID)
{
    REQUEST A, B;

    Init(&Port, 0, 4, NULL, PciExpressRootPort);
    Init(&Bridge, 1, 2, &Port, PciExpressToPciXBridge);
    Bridge.Device.PciConfig.u.type1.SecondaryBus = 2;
    Init(&First, 2, 1, &Bridge, PciExpressLegacyEndpoint);
    Init(&Second, 2, 2, &Bridge, PciExpressLegacyEndpoint);
    Start(0, FALSE);
    Arm(&First, &A, PowerSystemSleeping3);
    Arm(&Second, &B, PowerSystemSleeping3);
    *Word(&First, PM_OFFSET) |= 0x8000;
    HOST_CHECK(Interrupt(0x10110, 1));
    Drain();
    HostRunWorkItems();
    HOST_CHECK(A.Completed == 1 && A.Irp.IoStatus.Status == STATUS_SUCCESS && !B.Completed);
    Arm(&First, &A, PowerSystemSleeping3);
    *Word(&First, PM_OFFSET) |= 0x8000;
    HOST_CHECK(Interrupt(0x10200, 1));
    Drain();
    HostRunWorkItems();
    HOST_CHECK(A.Completed == 1 && A.Irp.IoStatus.Status == STATUS_SUCCESS && !B.Completed);
    HOST_CHECK(Interrupt(0x10220, 0) && !Queued);
    Second.Gone = TRUE;
    HOST_CHECK(Interrupt(0x10210, 0) && !Queued);
    LbpStopWake(&Second.Device);
    HostRunWorkItems();
    HOST_CHECK(B.Completed == 1 && B.Irp.IoStatus.Status == STATUS_NO_SUCH_DEVICE);
    Stop();
}

static VOID
TestRaces(VOID)
{
    REQUEST A, B;

    Init(&Port, 0, 4, NULL, PciExpressRootPort);
    Init(&First, 1, 0, &Port, PciExpressEndpoint);
    Start(0, FALSE);
    First.Device.Node = Firmware("\\_SB.HOST");
    for (ULONG I = 0; I < 2; ++I)
    {
        Arm(&First, &A, PowerSystemSleeping3);
        *Word(&First, PM_OFFSET) |= 0x8000;
        if (!I)
            LbpSignalWake(&First.Device);
        HOST_CHECK(Interrupt(0x10100, I));
        if (I)
            LbpSignalWake(&First.Device);
        Drain();
        HostRunWorkItems();
        HOST_CHECK(A.Completed == 1 && A.Irp.IoStatus.Status == STATUS_SUCCESS);
    }
    First.Device.Node = NULL;
    Arm(&First, &A, PowerSystemSleeping3);
    *Word(&First, PM_OFFSET) |= 0x8000;
    HOST_CHECK(Interrupt(0x10100, 1));
    HOST_CHECK(IoCancelIrp(&A.Irp));
    Arm(&First, &B, PowerSystemSleeping3);
    Drain();
    HostRunWorkItems();
    HOST_CHECK(A.Completed == 1 && A.Irp.IoStatus.Status == STATUS_CANCELLED && !B.Completed);
    *Word(&First, PM_OFFSET) |= 0x8000;
    HOST_CHECK(Interrupt(0x10100, 1));
    LbpStopWake(&First.Device);
    Drain();
    HostRunWorkItems();
    HOST_CHECK(B.Completed == 1 && B.Irp.IoStatus.Status == STATUS_NO_SUCH_DEVICE);
    HOST_CHECK(Interrupt(0x10100, 0) && !Queued);
    LbpStartWake(&First.Device);
    Arm(&First, &A, PowerSystemSleeping3);
    *Word(&First, PM_OFFSET) |= 0x8000;
    HOST_CHECK(Interrupt(0x10100, 1));
    Drain();
    LbpStopWake(&First.Device);
    HostRunWorkItems();
    HOST_CHECK(A.Completed == 1 && A.Irp.IoStatus.Status == STATUS_SUCCESS);
    LbpStartWake(&First.Device);
    Arm(&First, &A, PowerSystemSleeping3);
    *Word(&First, PM_OFFSET) |= 0x8000;
    HOST_CHECK(Interrupt(0x10100, 1));
    Port.Gone = TRUE;
    HOST_CHECK(!Interrupt(MAXULONG, 0));
    Stop();
    HOST_CHECK(A.Completed == 1 && A.Irp.IoStatus.Status == STATUS_NO_SUCH_DEVICE);
    HOST_CHECK(First.Device.RemoveLock.Common.IoCount == 1);
    HOST_CHECK(Submit(&First, &B, PowerSystemSleeping3) == STATUS_NO_SUCH_DEVICE);
    HOST_CHECK(!First.Device.Wake.Armed);
    if (First.Device.Wake.Armed)
    {
        HOST_CHECK(IoCancelIrp(&B.Irp));
        HostRunWorkItems();
    }
}

static VOID
TestPower(VOID)
{
    REQUEST A, B;

    Init(&Port, 0, 4, NULL, PciExpressRootPort);
    Init(&First, 1, 0, &Port, PciExpressEndpoint);
    Init(&Second, 1, 1, &Port, PciExpressEndpoint);
    Start(0, FALSE);
    HOST_CHECK(*Word(&Port, CONTROL) == 13);
    Arm(&Port, &A, PowerSystemSleeping3);
    *Word(&Port, PM_OFFSET) |= 0x8000;
    HOST_CHECK(Interrupt(0x10020, 1));
    Drain();
    HostRunWorkItems();
    HOST_CHECK(A.Completed == 1 && A.Irp.IoStatus.Status == STATUS_SUCCESS);
    LbpArmSleep(PowerSystemSleeping3);
    HOST_CHECK(*Word(&Port, CONTROL) == 5);
    LbpDisarmSleep();
    Arm(&First, &A, PowerSystemSleeping1);
    LbpArmSleep(PowerSystemSleeping3);
    HOST_CHECK(*Word(&Port, CONTROL) == 5);
    HOST_CHECK(!*Word(&First, PM_OFFSET));
    LbpDisarmSleep();
    HOST_CHECK(*Word(&First, PM_OFFSET) == 0x100);
    Arm(&Second, &B, PowerSystemSleeping3);
    LbpArmSleep(PowerSystemSleeping3);
    HOST_CHECK(*Word(&Port, CONTROL) == 13);
    HOST_CHECK(!*Word(&First, PM_OFFSET));
    HOST_CHECK(*Word(&Second, PM_OFFSET) == 0x100);
    *Word(&Port, CONTROL) = 5;
    LbpDisarmSleep();
    HOST_CHECK(*Word(&First, PM_OFFSET) == 0x100);
    HOST_CHECK(*Word(&Port, CONTROL) == 13);
    HOST_CHECK(LbpSetFunctionPower(&Port.Device, PowerDeviceD3, PowerActionNone) == STATUS_SUCCESS);
    HOST_CHECK(*Word(&Port, CONTROL) == 5);
    HOST_CHECK(!Interrupt(0x10100, 0));
    *RootStatus() = 0;
    HOST_CHECK(LbpSetFunctionPower(&Port.Device, PowerDeviceD0, PowerActionNone) == STATUS_SUCCESS);
    HOST_CHECK(*Word(&Port, CONTROL) == 13);
    *Word(&First, PM_OFFSET) |= 0x8000;
    FailClear = TRUE;
    HOST_CHECK(Interrupt(0x10100, 0));
    HOST_CHECK(!Queued && *RootStatus() == 0x10100 && *Word(&Port, CONTROL) == 5);
    FailClear = FALSE;
    Stop();
    HOST_CHECK(A.Completed == 1 && A.Irp.IoStatus.Status == STATUS_NO_SUCH_DEVICE);
    HOST_CHECK(B.Completed == 1 && B.Irp.IoStatus.Status == STATUS_NO_SUCH_DEVICE);
}

static VOID
TestCollector(VOID)
{
    REQUEST A, B;

    Init(&Port, 0, 4, NULL, PciExpressRootComplexEventCollector);
    Init(&First, 0, 5, NULL, PciExpressRootComplexIntegratedEndpoint);
    Init(&Other, 0, 6, NULL, PciExpressRootComplexIntegratedEndpoint);
    *Word(&Port, 0x100) = PCI_EXPRESS_RC_EVENT_COLLECTOR_ENDPOINT_ASSOCIATION_CAP_ID;
    *Word(&Port, 0x102) = 2;
    *Word(&Port, 0x108) = 2 << 8;
    *Word(&Port, 0x10a) = 3;
    *Word(&Port, 0x104) = 1 << 5;
    Start(0, FALSE);
    HOST_CHECK(Handler != NULL);
    if (!Handler)
        return;
    Arm(&First, &A, PowerSystemSleeping3);
    Arm(&Other, &B, PowerSystemSleeping3);
    *Word(&First, PM_OFFSET) |= 0x8000;
    *Word(&Other, PM_OFFSET) |= 0x8000;
    HOST_CHECK(Interrupt(0x10030, 0) && !Queued);
    HOST_CHECK(Interrupt(0x10028, 1));
    Drain();
    HostRunWorkItems();
    HOST_CHECK(A.Completed == 1 && !B.Completed && *Word(&Other, PM_OFFSET) == 0x8100);
    HOST_CHECK(IoCancelIrp(&B.Irp));
    HostRunWorkItems();
    Init(&Second, 3, 7, NULL, PciExpressRootComplexIntegratedEndpoint);
    Arm(&Second, &B, PowerSystemSleeping3);
    *Word(&Second, PM_OFFSET) |= 0x8000;
    HOST_CHECK(Interrupt(0x10338, 1));
    Drain();
    HostRunWorkItems();
    HOST_CHECK(B.Completed == 1 && B.Irp.IoStatus.Status == STATUS_SUCCESS);
    Stop();
}

#include "t_hotplug.c"

PBUS_DEVICE
LbpReferenceErrorBus(PBUS_DEVICE Root, ULONG Number)
{
    PBUS_DEVICE Parent = Number ? &Down : &Bus;

    HOST_CHECK(Root == &Port.Device && KeGetCurrentIrql() == PASSIVE_LEVEL);
    return Number <= 1 && NT_SUCCESS(IoAcquireRemoveLock(&Parent->RemoveLock, Root)) ? Parent : NULL;
}

static VOID
MakeAer(FUNCTION *Function)
{
    *(PULONG)(Function->Config + 256) = (AER_OFFSET << 20) | 0x10003;
    *(PULONG)(Function->Config + AER_OFFSET) = 0x10001;
    DEV_CONTROL(*Function) = 0x2020;
}

static VOID
TestAer(VOID)
{
    Init(&Port, 0, 4, NULL, PciExpressRootPort);
    MakeAer(&Port);
    AerAccesses = 0;
    Start(0, FALSE);
    HOST_CHECK(!AerAccesses && DEV_CONTROL(Port) == 0x2020 && !AER_VALUE(Port, RootErrorCommand));
    HOST_CHECK(!Interrupt(0, 0) && !AerAccesses);
    Stop();

    Init(&Port, 0, 4, NULL, PciExpressRootPort);
    InitializeListHead(&Bus.Children);
    IoInitializeRemoveLock(&Bus.RemoveLock, BUS_TAG, 0, 0);
    InsertTailList(&Bus.Children, &Port.Device.Link);
    Port.Device.Reported = TRUE;
    Port.Device.NativeAer = TRUE;
    MakeAer(&Port);
    AER_VALUE(Port, RootErrorStatus) = 2UL << 27;
    Start(4, TRUE);
    HOST_CHECK(DEV_CONTROL(Port) == 0x2027);
    HOST_CHECK(AER_VALUE(Port, RootErrorCommand) == 7);
    HOST_CHECK(!Interrupt(0, 0));
    AER_VALUE(Port, RootErrorStatus) |= 1;
    AER_VALUE(Port, ErrorSourceId) = 0x20;
    AER_VALUE(Port, CorrectableErrorStatus) = 0x41;
    DEV_STATUS(Port) = 0x31;
    HOST_CHECK(Interrupt(0, 0));
    Drain();
    HostRunWorkItems();
    HOST_CHECK(AER_VALUE(Port, RootErrorStatus) == (2UL << 27));
    HOST_CHECK(!AER_VALUE(Port, CorrectableErrorStatus));
    HOST_CHECK(DEV_STATUS(Port) == 0x30);
    HOST_CHECK(AER_VALUE(Port, RootErrorCommand) == 7);
    HOST_CHECK(LbpSetFunctionPower(&Port.Device, PowerDeviceD3, PowerActionNone) == STATUS_SUCCESS);
    HOST_CHECK(!AER_VALUE(Port, RootErrorCommand));
    DEV_CONTROL(Port) = 0;
    HOST_CHECK(LbpSetFunctionPower(&Port.Device, PowerDeviceD0, PowerActionNone) == STATUS_SUCCESS);
    HOST_CHECK(AER_VALUE(Port, RootErrorCommand) == 7 && DEV_CONTROL(Port) == 0x2027);
    KeWaitForSingleObject(&Port.Device.Lock, Executive, KernelMode, FALSE, NULL);
    LbpHoldFunction(&Port.Device);
    DEV_CONTROL(Port) = 0;
    AER_VALUE(Port, RootErrorCommand) = 0;
    HOST_CHECK(LbpReturnFunction(&Port.Device) == STATUS_SUCCESS);
    KeReleaseMutex(&Port.Device.Lock, FALSE);
    HOST_CHECK(AER_VALUE(Port, RootErrorCommand) == 7 && DEV_CONTROL(Port) == 0x2027);
    Stop();
    HOST_CHECK(!AER_VALUE(Port, RootErrorCommand));
    HOST_CHECK(Bus.RemoveLock.Common.IoCount == 1);

    Init(&Port, 0, 4, NULL, PciExpressRootPort);
    Init(&First, 1, 0, &Port, PciExpressUpstreamSwitchPort);
    Init(&Second, 1, 0, &Port, PciExpressEndpoint);
    InitializeListHead(&Down.Children);
    KeInitializeMutex(&Down.Lock, 0);
    IoInitializeRemoveLock(&Down.RemoveLock, BUS_TAG, 0, 0);
    First.Device.Parent = Second.Device.Parent = &Down;
    First.Device.Reported = Second.Device.Reported = TRUE;
    First.Device.PciConfig.HeaderType = PCI_BRIDGE_TYPE;
    Second.Device.SlotNumber.u.bits.FunctionNumber = 3;
    InsertTailList(&Down.Children, &First.Device.Link);
    InsertTailList(&Down.Children, &Second.Device.Link);
    Port.Device.NativeAer = First.Device.NativeAer = Second.Device.NativeAer = TRUE;
    MakeAer(&Port);
    MakeAer(&First);
    MakeAer(&Second);
    AER_VALUE(Port, RootErrorStatus) = 1UL << 27;
    Start(4, TRUE);
    HOST_CHECK(ErrorHandler != NULL);
    {
        struct { IRP Irp; IO_STACK_LOCATION Stack[2]; } StartIrp = {0};

        StartIrp.Irp.Tail.Overlay.CurrentStackLocation = StartIrp.Stack;
        StartIrp.Irp.StackCount = StartIrp.Irp.CurrentLocation = 1;
        HOST_CHECK(LbpStart(&First.Device, &StartIrp.Irp) == STATUS_SUCCESS);
        HOST_CHECK(LbpStart(&Second.Device, &StartIrp.Irp) == STATUS_SUCCESS);
    }
    HOST_CHECK(DEV_CONTROL(First) == 0x2027 && DEV_CONTROL(Second) == 0x2020);
    AER_VALUE(Port, RootErrorStatus) |= 0x25;
    AER_VALUE(Port, ErrorSourceId) = 0x01030100;
    AER_VALUE(First, CorrectableErrorStatus) = 0x40;
    AER_VALUE(Second, UncorrectableErrorStatus) = 0x4000;
    DEV_STATUS(First) = 0x11;
    DEV_STATUS(Second) = 0x22;
    if (ErrorHandler)
    {
        KIRQL Irql;

        KeRaiseIrql(6, &Irql);
        HOST_CHECK(ErrorHandler((PKINTERRUPT)&ErrorHandler, Context));
        KeLowerIrql(Irql);
    }
    Drain();
    HostRunWorkItems();
    HOST_CHECK(AER_VALUE(Port, RootErrorStatus) == (1UL << 27));
    HOST_CHECK(!AER_VALUE(First, CorrectableErrorStatus) && DEV_STATUS(First) == 0x10);
    HOST_CHECK(!AER_VALUE(Second, UncorrectableErrorStatus) && DEV_STATUS(Second) == 0x20);
    HOST_CHECK(Down.RemoveLock.Common.IoCount == 1);
    AER_VALUE(Port, RootErrorStatus) |= 1;
    AER_VALUE(First, CorrectableErrorStatus) = 0x80;
    HOST_CHECK(Interrupt(0, 0));
    Drain();
    Stop();
    HOST_CHECK(AER_VALUE(First, CorrectableErrorStatus) == 0x80);
    HOST_CHECK(!AER_VALUE(Port, RootErrorCommand));

    Init(&Port, 0, 4, NULL, PciExpressRootPort);
    Port.Device.NativeAer = TRUE;
    *(PULONG)(Port.Config + 256) = (0xffcUL << 20) | 0x10003;
    *(PULONG)(Port.Config + 0xffc) = 0x10001;
    Start(0, FALSE);
    HOST_CHECK(!Port.Device.Pme->Aer && !DEV_CONTROL(Port));
    Stop();

    Init(&Port, 0, 4, NULL, PciExpressRootPort);
    Port.Device.NativeAer = TRUE;
    MakeAer(&Port);
    AER_VALUE(Port, RootErrorCommand) = 7;
    Fail = TRUE;
    Start(0, FALSE);
    Fail = FALSE;
    HOST_CHECK(!Port.Device.Pme && !AER_VALUE(Port, RootErrorCommand) && DEV_CONTROL(Port) == 0x2020);

    Init(&Port, 0, 4, NULL, PciExpressRootPort);
    Port.Device.NativeAer = TRUE;
    MakeAer(&Port);
    AER_VALUE(Port, RootErrorCommand) = 7;
    AER_VALUE(Port, RootErrorStatus) = 5UL << 27;
    Start(4, TRUE);
    HOST_CHECK(Handler && !ErrorHandler && !AER_VALUE(Port, RootErrorCommand));
    HOST_CHECK(!Interrupt(0, 0));
    Stop();
}

int
main(int Count, char **Arguments)
{
    REQUEST A, B;

    LoadFirmware(TEST_AML);
    KeInitializeMutex(&Bus.Lock, 0);
    LbpInitializeWake();
    if (Count == 3 && !strcmp(Arguments[1], "card-trace"))
    {
        TestCardTrace(Arguments[2]);
        LbpFreeHeap(&LbpNamespaceHeap);
        return HOST_CHECK_DONE();
    }
    if (Count == 2 && !strcmp(Arguments[1], "hotplug"))
    {
        TestHotPlug();
        LbpFreeHeap(&LbpNamespaceHeap);
        return HOST_CHECK_DONE();
    }
    Init(&Port, 0, 4, NULL, PciExpressRootPort);
    HOST_CHECK(Port.Device.Messages.MsiCount == 4 && Port.Device.Messages.Entries == 4);
    HOST_CHECK(LbpMessageLimit(&Port.Device) >= 4);
    Init(&First, 1, 0, &Port, PciExpressEndpoint);
    Init(&Second, 1, 1, &Port, PciExpressEndpoint);
    Start(0, FALSE);
    Arm(&First, &A, PowerSystemSleeping3);
    Arm(&Second, &B, PowerSystemSleeping3);
    HOST_CHECK(Handler && Share && Vector == 0x60);
    HOST_CHECK(*Word(&Port, CONTROL) == 13);
    if (Handler)
    {
        HOST_CHECK(!Interrupt(0, 0) && !Acks);
        *Word(&First, PM_OFFSET) |= 0x8000;
        *Word(&Second, PM_OFFSET) |= 0x8000;
        PendingOnly = TRUE;
        Pending = 0x10108;
        HOST_CHECK(Interrupt(0x30100, 1));
        Drain();
        HostRunWorkItems();
    }
    HOST_CHECK(Acks == 2 && Clears == 2);
    HOST_CHECK(A.Completed == 1 && A.Irp.IoStatus.Status == STATUS_SUCCESS);
    HOST_CHECK(B.Completed == 1 && B.Irp.IoStatus.Status == STATUS_SUCCESS);
    if (Handler)
    {
        Stop();
        TestRoutes();
        TestBridge();
        TestRaces();
        TestPower();
        TestCollector();
        HOST_CHECK(Disconnects == 8);
        TestAer();
    }
    LbpFreeHeap(&LbpNamespaceHeap);
    return HOST_CHECK_DONE();
}
