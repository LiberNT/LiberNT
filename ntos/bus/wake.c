/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The state of a device in each sleep, and the devices that end one
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "bus.h"
#include "port.h"

#define BUS_PMC_D1          0x0200
#define BUS_PMC_D2          0x0400
#define BUS_PMC_SIGNAL_D0   0x0800
#define BUS_PMC_SIGNALS     0xF800
#define BUS_DEEPEST_SXW     4

typedef struct _BUS_POWER_MAP
{
    DEVICE_POWER_STATE States[PowerSystemMaximum];
    BOOLEAN Middle[2], Signals[4];
    SYSTEM_POWER_STATE SystemWake;
    DEVICE_POWER_STATE DeviceWake;
    BUS_WAKE_EVENT Event;
} BUS_POWER_MAP;

/* The spin lock guards the requests and the list of armed devices; what the firmware was told belongs to the AML mutex */
static KSPIN_LOCK LbpWakeLock;
static LIST_ENTRY LbpArmed = {&LbpArmed, &LbpArmed}, LbpSleepers = {&LbpSleepers, &LbpSleepers};
static KMUTEX LbpWakeSetup;

static WORKER_THREAD_ROUTINE LbpWakeWorker, LbpWaitWorker;
static DRIVER_CANCEL LbpCancelWake;

static LIST_ENTRY LbpPmePorts = {&LbpPmePorts, &LbpPmePorts};
static SYSTEM_POWER_STATE LbpPmeSleep;
static KSPIN_LOCK LbpPmeLock;

static VOID LbpEndWaitsLocked(PBUS_DEVICE Device, NTSTATUS Status, BOOLEAN Removed);

/* Different port DIRQLs share the armed list. Writers take the wake lock first, the ISR takes only this lock. */
KIRQL
LbpLockPme(VOID)
{
    KIRQL Irql;

    KeRaiseIrql(HIGH_LEVEL, &Irql);
    KeAcquireSpinLockAtDpcLevel(&LbpPmeLock);
    return Irql;
}

VOID
LbpUnlockPme(KIRQL Irql)
{
    ASSERT(KeGetCurrentIrql() == HIGH_LEVEL);
    KeReleaseSpinLockFromDpcLevel(&LbpPmeLock);
    KeLowerIrql(Irql);
}

VOID
LbpReferencePort(BUS_PME_PORT *Port)
{
    LONG Count = InterlockedIncrement(&Port->References);

    ASSERT(Count > 1);
    UNREFERENCED_PARAMETER(Count);
}

VOID
LbpReleasePort(BUS_PME_PORT *Port)
{
    LONG Count = InterlockedDecrement(&Port->References);

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(Count >= 0);
    if (!Count)
    {
        ObDereferenceObject(Port->Device->Self);
        ExFreePoolWithTag(Port, BUS_TAG);
    }
}

static USHORT
LbpRequester(PBUS_DEVICE Device)
{
    return (USHORT)((Device->BusNumber << 8) | (Device->SlotNumber.u.bits.DeviceNumber << 3) | Device->SlotNumber.u.bits.FunctionNumber);
}

static BOOLEAN
LbpPmeBelow(BUS_PME_PORT *Port, PBUS_DEVICE Device)
{
    PBUS_DEVICE Root = Port->Device;

    if (Port->Downstream || !Device->NativePme || !Device->Wake.Pmcsr || Device->Segment != Root->Segment)
        return FALSE;
    if (Device == Root)
        return TRUE;
    if (!Port->Collector)
        return Device->Wake.Port == Root;
    if (Device->Wake.ExpressType != PciExpressRootComplexIntegratedEndpoint)
        return FALSE;
    if (Device->BusNumber == Root->BusNumber)
        return !!(Port->Bitmap & (1UL << Device->SlotNumber.u.bits.DeviceNumber));
    return Device->BusNumber >= Port->FirstBus && Device->BusNumber <= Port->LastBus;
}

static VOID
LbpPmeControl(BUS_PME_PORT *Port, BOOLEAN Enable)
{
    PCI_EXPRESS_ROOT_CONTROL_REGISTER Control;
    PBUS_DEVICE Device = Port->Device;
    ULONG Offset = Device->Messages.Root + FIELD_OFFSET(PCI_EXPRESS_CAPABILITY, RootControl);

    ASSERT(KeGetCurrentIrql() == HIGH_LEVEL);
    ASSERT(Device->NativePme);
    ASSERT(Device->Messages.Root != 0);
    Port->Enabled = FALSE;
    if (!LbpConfig(Device, Offset, &Control, sizeof(Control), FALSE) || Control.AsUSHORT == MAXUSHORT)
        return;
    if (Control.PMEInterruptEnable != Enable)
    {
        Control.PMEInterruptEnable = Enable;
        if (!LbpConfig(Device, Offset, &Control, sizeof(Control), TRUE))
            return;
    }
    Port->Enabled = Enable;
}

BOOLEAN
LbpPmeAllowed(PBUS_DEVICE Device)
{
    ASSERT(KeGetCurrentIrql() == HIGH_LEVEL);
    ASSERT(Device->NativePme);
    return Device->Wake.PmeSleep && Device->Wake.PmeSleep >= LbpPmeSleep;
}

static VOID
LbpUpdatePort(BUS_PME_PORT *Port, BOOLEAN Restore)
{
    PLIST_ENTRY Link;
    BOOLEAN Enable = LbpPmeSleep == PowerSystemUnspecified;

    ASSERT(KeGetCurrentIrql() == HIGH_LEVEL);
    if (!Port->Powered || Port->Downstream)
        return;
    for (Link = LbpArmed.Flink; !Enable && Link != &LbpArmed; Link = Link->Flink)
    {
        PBUS_DEVICE Device = CONTAINING_RECORD(Link, BUS_DEVICE, Wake.Link);

        if (LbpPmeBelow(Port, Device) && LbpPmeAllowed(Device))
        {
            Enable = TRUE;
            break;
        }
    }
    if (Restore || Port->Enabled != Enable)
        LbpPmeControl(Port, Enable);
}

static VOID
LbpUpdatePorts(PBUS_DEVICE Device, SYSTEM_POWER_STATE State)
{
    PLIST_ENTRY Link;

    ASSERT(KeGetCurrentIrql() == HIGH_LEVEL);
    if (!Device)
        LbpPmeSleep = State;
    for (Link = LbpPmePorts.Flink; Link != &LbpPmePorts; Link = Link->Flink)
    {
        BUS_PME_PORT *Port = CONTAINING_RECORD(Link, BUS_PME_PORT, Link);

        if (!Device || LbpPmeBelow(Port, Device))
            LbpUpdatePort(Port, !Device);
    }
}

static USHORT
LbpFindAer(PBUS_DEVICE Device)
{
    PCI_EXPRESS_ENHANCED_CAPABILITY_HEADER Header;
    ULONG Offset = sizeof(PCI_COMMON_CONFIG);
    ULONG Size = Device->Wake.ExpressType == PciExpressRootPort ? sizeof(PCI_EXPRESS_ROOTPORT_AER_CAPABILITY) :
                 RTL_SIZEOF_THROUGH_FIELD(PCI_EXPRESS_AER_CAPABILITY, CorrectableErrorStatus);

    ASSERT(Device->NativeAer && Device->NativeExpress);
    ASSERT(Device->Lock.OwnerThread == KeGetCurrentThread());
    for (ULONG I = 0; I < (PCI_EXTENDED_CONFIG_LENGTH - sizeof(PCI_COMMON_CONFIG)) / sizeof(Header); ++I)
    {
        if (Offset < sizeof(PCI_COMMON_CONFIG) || (Offset & 3) ||
            !LbpConfig(Device, Offset, &Header, sizeof(Header), FALSE) || Header.CapabilityID == MAXUSHORT)
            break;
        if (Header.CapabilityID == PCI_EXPRESS_ADVANCED_ERROR_REPORTING_CAP_ID)
            return Header.Version && Offset <= PCI_EXTENDED_CONFIG_LENGTH - Size ? (USHORT)Offset : 0;
        if (Header.Next == Offset)
            break;
        Offset = Header.Next;
    }
    return 0;
}

static BOOLEAN
LbpAerCommand(PBUS_DEVICE Device, USHORT Aer, BOOLEAN Enable)
{
    PCI_EXPRESS_ROOT_ERROR_COMMAND Command;
    ULONG Offset = Aer + FIELD_OFFSET(PCI_EXPRESS_ROOTPORT_AER_CAPABILITY, RootErrorCommand);

    ASSERT(KeGetCurrentIrql() == HIGH_LEVEL);
    ASSERT(Device->NativeAer);
    ASSERT(Aer != 0);
    if (!LbpConfig(Device, Offset, &Command, sizeof(Command), FALSE) || Command.AsULONG == MAXULONG)
        return FALSE;
    Command.CorrectableErrorReportingEnable = Enable;
    Command.NonFatalErrorReportingEnable = Enable;
    Command.FatalErrorReportingEnable = Enable;
    return LbpConfig(Device, Offset, &Command, sizeof(Command), TRUE);
}

static BOOLEAN
LbpAerInterrupt(BUS_PME_PORT *Port)
{
    PCI_EXPRESS_ROOT_ERROR_STATUS Status;
    KIRQL Irql = LbpLockPme();
    ULONG Offset = Port->Aer + FIELD_OFFSET(PCI_EXPRESS_ROOTPORT_AER_CAPABILITY, RootErrorStatus);
    BOOLEAN Handled = FALSE;

    if (Port->AerEnabled && !Port->AerPending && LbpConfig(Port->Device, Offset, &Status, sizeof(Status), FALSE) &&
        Status.AsULONG != MAXULONG && (Status.CorrectableErrorReceived || Status.UncorrectableErrorReceived))
    {
        ASSERT(Port->Powered);
        ASSERT(Port->Aer);
        Handled = TRUE;
        if (LbpAerCommand(Port->Device, Port->Aer, FALSE))
        {
            Port->AerPending = TRUE;
            KeInsertQueueDpc(&Port->Dpc, NULL, NULL);
        }
    }
    LbpUnlockPme(Irql);
    return Handled;
}

VOID
LbpPowerAer(PBUS_DEVICE Device, BOOLEAN Powered)
{
    BUS_PME_PORT *Port = Device->Pme;
    BOOLEAN Success;
    KIRQL Irql;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(Device->Lock.OwnerThread == KeGetCurrentThread());
    ASSERT(Port->Aer && Device->NativeAer);
    Irql = LbpLockPme();
    if (!Powered && !Port->AerEnabled)
    {
        LbpUnlockPme(Irql);
        return;
    }
    if (!Powered)
        Port->AerPending = FALSE;
    Success = LbpAerCommand(Port->Device, Port->Aer, Powered && !Port->AerPending);
    Port->AerEnabled = Powered && Success;
    LbpUnlockPme(Irql);
    if (!Success)
        DPRINT1("PCI: %02lx:%lx cannot set AER interrupt enables\n", Device->BusNumber, Device->Address);
    else if (Powered)
        LbpAerInterrupt(Port);
}

VOID
LbpStartAer(PBUS_DEVICE Device)
{
    PCI_EXPRESS_DEVICE_CONTROL_REGISTER Control;
    USHORT Offset;

    ASSERT(Device->Lock.OwnerThread == KeGetCurrentThread());
    ASSERT(Device->NativeAer);
    ASSERT(Device->NativeExpress);
    if (PCI_CONFIGURATION_TYPE(&Device->PciConfig) != PCI_BRIDGE_TYPE ||
        (Device->Wake.ExpressType == PciExpressRootPort ? !Device->Pme || !Device->Pme->Aer : !LbpFindAer(Device)) ||
        !LbpFindCapability(Device, PCI_CAPABILITY_ID_PCI_EXPRESS, &Offset))
        return;
    Offset += FIELD_OFFSET(PCI_EXPRESS_CAPABILITY, DeviceControl);
    if (Offset > sizeof(PCI_COMMON_CONFIG) - sizeof(Control) ||
        !LbpConfig(Device, Offset, &Control, sizeof(Control), FALSE) || Control.AsUSHORT == MAXUSHORT)
        return;
    Control.CorrectableErrorEnable = TRUE;
    Control.NonFatalErrorEnable = TRUE;
    Control.FatalErrorEnable = TRUE;
    if (!LbpConfig(Device, Offset, &Control, sizeof(Control), TRUE))
        DPRINT1("PCI: %02lx:%lx cannot enable error reporting\n", Device->BusNumber, Device->Address);
}

static ULONG
LbpClearError(PBUS_DEVICE Device, ULONG Offset)
{
    ULONG Bits;

    ASSERT(Device->Lock.OwnerThread == KeGetCurrentThread());
    ASSERT(Device->NativeAer);
    if (!LbpConfig(Device, Offset, &Bits, sizeof(Bits), FALSE) || Bits == MAXULONG ||
        (Bits && !LbpConfig(Device, Offset, &Bits, sizeof(Bits), TRUE)))
        return MAXULONG;
    return Bits;
}

static VOID
LbpReportError(BUS_PME_PORT *Port, USHORT Id, ULONG RootStatus)
{
    PBUS_DEVICE Root = Port->Device;
    PBUS_DEVICE Bus = LbpReferenceErrorBus(Root, Id >> 8);
    ULONG Corrected = 0, Uncorrected = 0, Status = 0;
    BOOLEAN Found = FALSE;
    PLIST_ENTRY Link;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    if (Bus)
    {
        KeWaitForSingleObject(&Bus->Lock, Executive, KernelMode, FALSE, NULL);
        for (Link = Bus->Children.Flink; !Bus->Missing && Link != &Bus->Children; Link = Link->Flink)
        {
            PBUS_DEVICE Device = CONTAINING_RECORD(Link, BUS_DEVICE, Link);
            USHORT Express, Aer;

            if (!Device->NativeAer || !Device->Reported || Device->Absent || Device->Missing || LbpRequester(Device) != Id ||
                (Bus == Root->Parent && Device != Root))
                continue;
            KeWaitForSingleObject(&Root->Lock, Executive, KernelMode, FALSE, NULL);
            if (Device != Root)
                KeWaitForSingleObject(&Device->Lock, Executive, KernelMode, FALSE, NULL);
            if (Root->Pme == Port && Port->Powered && !Root->Idle.Saved && Device->Started && !Device->PowerLost && !Device->Idle.Saved &&
                LbpFindCapability(Device, PCI_CAPABILITY_ID_PCI_EXPRESS, &Express) &&
                Express <= sizeof(PCI_COMMON_CONFIG) - RTL_SIZEOF_THROUGH_FIELD(PCI_EXPRESS_CAPABILITY, DeviceStatus))
            {
                USHORT Flags;
                ULONG Offset = Express + FIELD_OFFSET(PCI_EXPRESS_CAPABILITY, DeviceStatus);

                Aer = LbpFindAer(Device);
                if (Aer)
                {
                    Corrected = LbpClearError(Device, Aer + FIELD_OFFSET(PCI_EXPRESS_AER_CAPABILITY, CorrectableErrorStatus));
                    Uncorrected = LbpClearError(Device, Aer + FIELD_OFFSET(PCI_EXPRESS_AER_CAPABILITY, UncorrectableErrorStatus));
                }
                if (LbpConfig(Device, Offset, &Flags, sizeof(Flags), FALSE) && Flags != MAXUSHORT)
                {
                    Flags &= 0xf;
                    Status = Flags;
                    Found = (!Flags || LbpConfig(Device, Offset, &Flags, sizeof(Flags), TRUE)) &&
                            Corrected != MAXULONG && Uncorrected != MAXULONG;
                }
            }
            if (Device != Root)
                KeReleaseMutex(&Device->Lock, FALSE);
            KeReleaseMutex(&Root->Lock, FALSE);
            break;
        }
        KeReleaseMutex(&Bus->Lock, FALSE);
        IoReleaseRemoveLock(&Bus->RemoveLock, Root);
    }
    /* TODO: Submit uncorrectable errors to WHEA for recovery or fatal containment. */
    DPRINT1("PCI: AER %04lx:%02x:%02x.%u root %lx device %lx corrected %lx uncorrected %lx%s\n",
            (ULONG)Root->Segment, Id >> 8, (Id >> 3) & 31, Id & 7, RootStatus, Status, Corrected, Uncorrected, Found ? "" : " unavailable");
}

static VOID NTAPI
LbpAerWorker(PVOID Context)
{
    BUS_PME_PORT *Port = Context;
    PBUS_DEVICE Device = Port->Device;
    PCI_EXPRESS_ROOT_ERROR_STATUS Status;
    PCI_EXPRESS_ERROR_SOURCE_ID Source;
    ULONG Offset = Port->Aer + FIELD_OFFSET(PCI_EXPRESS_ROOTPORT_AER_CAPABILITY, RootErrorStatus);
    KIRQL Irql;
    BOOLEAN Report = FALSE, Retry = FALSE;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    KeWaitForSingleObject(&Device->Lock, Executive, KernelMode, FALSE, NULL);
    Irql = LbpLockPme();
    ASSERT(Port->AerQueued);
    if (Device->Pme == Port && Port->AerEnabled && Port->AerPending &&
        LbpConfig(Device, Offset, &Status, sizeof(Status), FALSE) && Status.AsULONG != MAXULONG &&
        (Status.CorrectableErrorReceived || Status.UncorrectableErrorReceived) &&
        LbpConfig(Device, Port->Aer + FIELD_OFFSET(PCI_EXPRESS_ROOTPORT_AER_CAPABILITY, ErrorSourceId), &Source, sizeof(Source), FALSE))
    {
        Status.AsULONG &= 0x7f;
        Report = LbpConfig(Device, Offset, &Status, sizeof(Status), TRUE);
    }
    LbpUnlockPme(Irql);
    KeReleaseMutex(&Device->Lock, FALSE);
    if (Report)
    {
        USHORT Corrected = (USHORT)Source.AsULONG, Uncorrected = (USHORT)(Source.AsULONG >> 16);

        if (Status.CorrectableErrorReceived)
            LbpReportError(Port, Corrected, Status.AsULONG);
        if (Status.UncorrectableErrorReceived && (!Status.CorrectableErrorReceived || Uncorrected != Corrected))
            LbpReportError(Port, Uncorrected, Status.AsULONG);
    }
    KeWaitForSingleObject(&Device->Lock, Executive, KernelMode, FALSE, NULL);
    Irql = LbpLockPme();
    Port->AerQueued = FALSE;
    if (Port->AerPending)
    {
        ASSERT(Device->Pme == Port);
        Port->AerPending = FALSE;
        Retry = Port->AerEnabled = Report && LbpAerCommand(Port->Device, Port->Aer, TRUE);
    }
    LbpUnlockPme(Irql);
    if (Retry)
        LbpAerInterrupt(Port);
    else if (Device->Pme == Port && Port->Powered && !Device->Idle.Saved)
        DPRINT1("PCI: %02lx:%lx could not service AER interrupt\n", Device->BusNumber, Device->Address);
    KeReleaseMutex(&Device->Lock, FALSE);
    LbpReleasePort(Port);
}

static VOID
LbpQueueAer(BUS_PME_PORT *Port)
{
    KIRQL Irql = LbpLockPme();
    BOOLEAN Queue = Port->AerPending && !Port->AerQueued;

    ASSERT(Irql == DISPATCH_LEVEL);
    if (Queue)
    {
        Port->AerQueued = TRUE;
        LbpReferencePort(Port);
    }
    LbpUnlockPme(Irql);
    if (Queue)
        ExQueueWorkItem(&Port->AerWork, DelayedWorkQueue);
}

VOID
LbpPowerPme(PBUS_DEVICE Device, BOOLEAN Powered)
{
    BUS_PME_PORT *Port = Device->Pme;
    KIRQL Irql;

    ASSERT(Device->Lock.OwnerThread == KeGetCurrentThread());
    ASSERT(Port != NULL);
    ASSERT(Port->Device == Device);
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    if (!Powered && Port->Aer)
        LbpPowerAer(Device, FALSE);
    if (!Powered && Port->Caps.HotPlugCapable)
        LbpPowerSlot(Port, FALSE);
    Irql = LbpLockPme();
    if (!Powered && Port->Enabled)
        LbpPmeControl(Port, FALSE);
    Port->Powered = Powered;
    if (Powered)
        LbpUpdatePort(Port, TRUE);
    Powered = Powered && !Port->Sleeping;
    LbpUnlockPme(Irql);
    if (Powered && Port->Aer)
        LbpPowerAer(Device, TRUE);
    if (Powered && Port->Caps.HotPlugCapable)
        LbpPowerSlot(Port, TRUE);
}

static VOID NTAPI
LbpPmeDpc(PKDPC Dpc, PVOID Context, PVOID First, PVOID Second)
{
    BUS_PME_PORT *Port = Context;
    PLIST_ENTRY Link;

    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);
    ASSERT(Dpc == &Port->Dpc);
    LbpQueueAer(Port);
    if (Port->Caps.HotPlugCapable)
        LbpQueueSlot(Port);
    if (Port->Downstream)
        return;
    KeAcquireSpinLockAtDpcLevel(&LbpWakeLock);
    for (Link = LbpArmed.Flink; Link != &LbpArmed; Link = Link->Flink)
    {
        PBUS_DEVICE Device = CONTAINING_RECORD(Link, BUS_DEVICE, Wake.Link);
        KIRQL Irql = LbpLockPme();
        BOOLEAN Signal = Device->Wake.PmePending && LbpPmeBelow(Port, Device);

        if (Signal)
            Device->Wake.PmePending = FALSE;
        LbpUnlockPme(Irql);
        if (Signal)
            LbpEndWaitsLocked(Device, STATUS_SUCCESS, FALSE);
    }
    KeReleaseSpinLockFromDpcLevel(&LbpWakeLock);
}

static BOOLEAN
LbpPmeRequester(BUS_PME_PORT *Port, USHORT Id, PBOOLEAN Notify)
{
    PLIST_ENTRY Link;

    ASSERT(KeGetCurrentIrql() == HIGH_LEVEL);
    for (Link = LbpArmed.Flink; Link != &LbpArmed; Link = Link->Flink)
    {
        PBUS_DEVICE Device = CONTAINING_RECORD(Link, BUS_DEVICE, Wake.Link);
        BUS_WAKE *Wake = &Device->Wake;
        PCI_PM_CAPABILITY Capability;

        if (!LbpPmeBelow(Port, Device) || (LbpRequester(Device) != Id &&
            (!Wake->Proxy || (Id != Wake->ProxyId && Id != Wake->SecondaryId))))
            continue;
        if (!LbpConfig(Device, Wake->Pmcsr, &Capability.PMCSR, sizeof(USHORT), FALSE) ||
            Capability.PMCSR.AsUSHORT == MAXUSHORT || !Capability.PMCSR.ControlStatus.PMEStatus)
            continue;
        if (!LbpConfig(Device, Wake->Pmcsr, &Capability.PMCSR, sizeof(USHORT), TRUE))
            return FALSE;
        if (LbpPmeAllowed(Device) && Capability.PMCSR.ControlStatus.PMEEnable)
        {
            Wake->PmePending = TRUE;
            *Notify = TRUE;
        }
    }
    return TRUE;
}

static BOOLEAN NTAPI
LbpPmeInterrupt(PKINTERRUPT Interrupt, PVOID Context)
{
    BUS_PME_PORT *Port = Context;
    PBUS_DEVICE Device = Port->Device;
    ULONG Offset = Device->Messages.Root + FIELD_OFFSET(PCI_EXPRESS_CAPABILITY, RootStatus);
    PCI_EXPRESS_ROOT_STATUS_REGISTER Status, Ack = {0};
    BOOLEAN Handled = FALSE, Notify = FALSE;
    ULONG I;

    ASSERT(KeGetCurrentIrql() >= DISPATCH_LEVEL);
    if (Port->Caps.HotPlugCapable)
        Handled = LbpSlotInterrupt(Port);
    if (Port->Downstream)
        return Handled;
    if (Device->NativeAer && LbpAerInterrupt(Port))
        Handled = TRUE;
    Ack.PMEStatus = 1;
    for (I = 0; I < 32; ++I)
    {
        KIRQL Irql = LbpLockPme();

        if (!Port->Enabled || !LbpConfig(Device, Offset, &Status, sizeof(Status), FALSE) || Status.AsULONG == MAXULONG)
        {
            LbpUnlockPme(Irql);
            break;
        }
        if (!Status.PMEStatus)
        {
            LbpUnlockPme(Irql);
            if (Handled && Status.PMEPending)
                continue;
            break;
        }
        Handled = TRUE;
        if (!LbpPmeRequester(Port, Status.PMERequestorId, &Notify) ||
            !LbpConfig(Device, Offset, &Ack, sizeof(Ack), TRUE))
        {
            LbpPmeControl(Port, FALSE);
            LbpUnlockPme(Irql);
            break;
        }
        LbpUnlockPme(Irql);
    }
    if (Notify)
        KeInsertQueueDpc(&Port->Dpc, NULL, NULL);
    return Handled;
}

static VOID
LbpCollectorFunctions(BUS_PME_PORT *Port)
{
    PCI_EXPRESS_ENHANCED_CAPABILITY_HEADER Header;
    ULONG Offset = sizeof(PCI_COMMON_CONFIG), Buses, I;

    Port->FirstBus = MAXUCHAR;
    for (I = 0; I < (PCI_EXTENDED_CONFIG_LENGTH - sizeof(PCI_COMMON_CONFIG)) / sizeof(Header); ++I)
    {
        if (Offset < sizeof(PCI_COMMON_CONFIG) || (Offset & 3) ||
            !LbpConfig(Port->Device, Offset, &Header, sizeof(Header), FALSE) || Header.CapabilityID == MAXUSHORT)
            return;
        if (Header.CapabilityID == PCI_EXPRESS_RC_EVENT_COLLECTOR_ENDPOINT_ASSOCIATION_CAP_ID)
        {
            if (Offset > PCI_EXTENDED_CONFIG_LENGTH - sizeof(Header) - sizeof(ULONG) ||
                !LbpConfig(Port->Device, Offset + sizeof(Header), &Port->Bitmap, sizeof(ULONG), FALSE))
                return;
            if (Header.Version >= 2 && Offset <= PCI_EXTENDED_CONFIG_LENGTH - sizeof(Header) - 2 * sizeof(ULONG) &&
                LbpConfig(Port->Device, Offset + sizeof(Header) + sizeof(ULONG), &Buses, sizeof(Buses), FALSE))
            {
                Port->FirstBus = (UCHAR)(Buses >> 8);
                Port->LastBus = (UCHAR)(Buses >> 16);
            }
            return;
        }
        Offset = Header.Next;
    }
}

static NTSTATUS
LbpPmeVector(BUS_PME_PORT *Port, PCM_PARTIAL_RESOURCE_LIST List, ULONG Number, PKINTERRUPT *Interrupt)
{
    PBUS_DEVICE Device = Port->Device;
    BOOLEAN Messages = Device->Messages.Active != 0;
    ULONG I, Vector;
    KIRQL Level, Irql;
    KINTERRUPT_MODE Mode;

    if (Messages && Number >= Device->Messages.Active)
        return STATUS_DEVICE_CONFIGURATION_ERROR;
    for (I = 0; I < List->Count; ++I)
    {
        PCM_PARTIAL_RESOURCE_DESCRIPTOR Item = &List->PartialDescriptors[I];
        BOOLEAN Shared = Item->ShareDisposition == CmResourceShareShared;

        if (Item->Type != CmResourceTypeInterrupt || Messages != !!(Item->Flags & CM_RESOURCE_INTERRUPT_MESSAGE))
            continue;
        if (Messages && Device->Messages.Extended && Number)
        {
            --Number;
            continue;
        }
        if (!Shared && !LbpOwnsPort(Device))
            return STATUS_DEVICE_BUSY;
        Vector = Item->u.Interrupt.Vector;
        if (Messages && !Device->Messages.Extended)
        {
            if (Vector > MAXULONG - Number)
                return STATUS_DEVICE_CONFIGURATION_ERROR;
            Vector += Number;
        }
        if (Item->u.Interrupt.Level < DISPATCH_LEVEL || Item->u.Interrupt.Level > HIGH_LEVEL || !Item->u.Interrupt.Affinity)
            return STATUS_DEVICE_CONFIGURATION_ERROR;
        Level = (KIRQL)Item->u.Interrupt.Level;
        Mode = (Item->Flags & CM_RESOURCE_INTERRUPT_LATCHED) ? Latched : LevelSensitive;
        Irql = LbpLockPme();
        if (!Port->Downstream)
            LbpPmeControl(Port, FALSE);
        LbpUnlockPme(Irql);
        return IoConnectInterrupt(Interrupt, LbpPmeInterrupt, Port, NULL, Vector, Level, Level, Mode, Shared, Item->u.Interrupt.Affinity, FALSE);
    }
    return STATUS_NOT_FOUND;
}

VOID
LbpConnectPme(PBUS_DEVICE Device, PCM_RESOURCE_LIST Translated)
{
    PCI_EXPRESS_CAPABILITIES_REGISTER Kind;
    BUS_PME_PORT *Port;
    PCI_EXPRESS_ROOT_ERROR_STATUS Error;
    USHORT Aer = 0;
    NTSTATUS Status;
    KIRQL Irql;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(Device->Lock.OwnerThread == KeGetCurrentThread());
    ASSERT(Device->NativePme);
    if (Device->Pme)
        return;
    if (Device->NativeAer && Device->Wake.ExpressType == PciExpressRootPort)
    {
        Aer = LbpFindAer(Device);
        if (Aer)
        {
            BOOLEAN Masked;

            Irql = LbpLockPme();
            Masked = LbpAerCommand(Device, Aer, FALSE);
            LbpUnlockPme(Irql);
            if (!Masked)
                DPRINT1("PCI: %02lx:%lx cannot mask AER interrupts\n", Device->BusNumber, Device->Address);
        }
    }
    if (!Translated || !Translated->Count ||
        !LbpConfig(Device, Device->Messages.Root + FIELD_OFFSET(PCI_EXPRESS_CAPABILITY, ExpressCapabilities), &Kind, sizeof(Kind), FALSE) ||
        Kind.DeviceType != Device->Wake.ExpressType)
        return;
    Port = ExAllocatePoolZero(NonPagedPoolNx, sizeof(*Port), BUS_TAG);
    if (!Port)
        return;
    Port->Device = Device;
    Port->Collector = Kind.DeviceType == PciExpressRootComplexEventCollector;
    Port->Downstream = Kind.DeviceType == PciExpressDownstreamSwitchPort;
    Port->Caps = Device->Messages.Slot;
    if (Port->Caps.HotPlugCapable)
        LbpInitializeSlot(Port);
    if (Port->Collector)
        LbpCollectorFunctions(Port);
    KeInitializeDpc(&Port->Dpc, LbpPmeDpc, Port);
    Status = LbpPmeVector(Port, &Translated->List->PartialResourceList, Kind.InterruptMessageNumber, &Port->Interrupt);
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("PCI: %02lx:%lx cannot connect its PME interrupt, 0x%08lx\n", Device->BusNumber, Device->Address, Status);
        ExFreePoolWithTag(Port, BUS_TAG);
        return;
    }
    if (Aer && LbpConfig(Device, Aer + FIELD_OFFSET(PCI_EXPRESS_ROOTPORT_AER_CAPABILITY, RootErrorStatus), &Error, sizeof(Error), FALSE) &&
        Error.AsULONG != MAXULONG)
    {
        if (Device->Messages.Active && Error.AdvancedErrorInterruptMessageNumber != Kind.InterruptMessageNumber)
            Status = LbpPmeVector(Port, &Translated->List->PartialResourceList, Error.AdvancedErrorInterruptMessageNumber, &Port->AerInterrupt);
        if (NT_SUCCESS(Status))
        {
            ExInitializeWorkItem(&Port->AerWork, LbpAerWorker, Port);
            Irql = LbpLockPme();
            Port->Aer = Aer;
            LbpUnlockPme(Irql);
        }
        else
        {
            Port->AerInterrupt = NULL;
            DPRINT1("PCI: %02lx:%lx cannot connect its AER interrupt, 0x%08lx\n", Device->BusNumber, Device->Address, Status);
        }
    }
    ObReferenceObject(Device->Self);
    Port->References = 1;
    Device->Pme = Port;
    Irql = LbpLockPme();
    InsertTailList(&LbpPmePorts, &Port->Link);
    Port->Sleeping = LbpPmeSleep != PowerSystemUnspecified;
    LbpUnlockPme(Irql);
    LbpPowerPme(Device, TRUE);
}

static VOID
LbpDisconnectPme(PBUS_DEVICE Device)
{
    BUS_PME_PORT *Port = Device->Pme;
    PLIST_ENTRY Link;
    KIRQL Irql, Level;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(Device->Lock.OwnerThread == KeGetCurrentThread());
    LbpPowerPme(Device, FALSE);
    KeAcquireSpinLock(&LbpWakeLock, &Irql);
    Level = LbpLockPme();
    RemoveEntryList(&Port->Link);
    LbpUnlockPme(Level);
    for (Link = LbpArmed.Flink; Link != &LbpArmed; Link = Link->Flink)
    {
        PBUS_DEVICE Child = CONTAINING_RECORD(Link, BUS_DEVICE, Wake.Link);

        if (Child != Device && LbpPmeBelow(Port, Child))
            LbpEndWaitsLocked(Child, STATUS_NO_SUCH_DEVICE, FALSE);
    }
    KeReleaseSpinLock(&LbpWakeLock, Irql);
    if (Port->AerInterrupt)
        IoDisconnectInterrupt(Port->AerInterrupt);
    IoDisconnectInterrupt(Port->Interrupt);
    if (Port->Caps.HotPlugCapable)
    {
        WriteRelease(&Device->NativeSlot, FALSE);
        Device->SlotBlocked = FALSE;
        KeCancelTimer(&Port->Timer);
        KeRemoveQueueDpc(&Port->ButtonDpc);
    }
    KeRemoveQueueDpc(&Port->Dpc);
    KeFlushQueuedDpcs();
    Device->Pme = NULL;
    LbpReleasePort(Port);
}

VOID
LbpInitializeWake(VOID)
{
    KeInitializeSpinLock(&LbpWakeLock);
    KeInitializeSpinLock(&LbpPmeLock);
    KeInitializeMutex(&LbpWakeSetup, 0);
}

VOID
LbpCreateWake(PBUS_DEVICE Device)
{
    InitializeListHead(&Device->Wake.Irps);
    InitializeListHead(&Device->Wake.Ended);
    InitializeListHead(&Device->Wake.Link);
    InitializeListHead(&Device->Wake.Sleeper);
    ExInitializeWorkItem(&Device->Wake.Work, LbpWakeWorker, Device);
}

/* The bridge a function is behind; the host bridge is a device of the ACPI bus */
static PBUS_DEVICE
LbpAbove(PBUS_DEVICE Device)
{
    PBUS_DEVICE Above;

    ASSERT(!Device->Fdo);
    if (!Device->Pci || Device->Bridge)
        return Device->Bridge;
    Above = LbpOurDevice(Device->Parent->Physical);
    ASSERT(!Above || !Above->Fdo);
    return Above;
}

static BOOLEAN
LbpHasState(const BUS_POWER_MAP *Map, DEVICE_POWER_STATE State)
{
    ASSERT(State >= PowerDeviceD0 && State <= PowerDeviceD3);
    return State == PowerDeviceD0 || State == PowerDeviceD3 || Map->Middle[State - PowerDeviceD1];
}

/* _PRW: the event, and the deepest sleep it ends */
static BOOLEAN
LbpReadWakeEvent(AML_CONTEXT *Context, AML_NODE *Node, BUS_WAKE_EVENT *Event)
{
    static const CHAR Digits[] = "0123456789ABCDEF";
    CHAR Level[] = "_L00", Edge[] = "_E00";
    AML_VALUE Package, *Number;
    AML_NODE *Scope;

    ASSERT(LbpAmlOwned());
    RtlZeroMemory(Event, sizeof(*Event));
    if (!AmlChild(Node, "_PRW"))
        return FALSE;
    if (!LbpValue(Context, Node, "_PRW", &Package) || Package.Kind != AmlPackage || Package.Size < 2 ||
        Package.Items[1].Kind != AmlInteger || Package.Items[1].Number > PowerSystemShutdown - PowerSystemWorking)
        return FALSE;
    Number = &Package.Items[0];
    if (Number->Kind == AmlPackage && Number->Size == 2 && Number->Items[0].Kind == AmlReference)
    {
        Event->GpeDevice = Number->Items[0].Object;
        if (!Event->GpeDevice)
            return FALSE;
        ++Number->Items;
        Number = Number->Items;
    }
    if (Number->Kind != AmlInteger || Number->Number > MAXUSHORT || !LbpWakeEventExists(Event->GpeDevice, (USHORT)Number->Number))
        return FALSE;
    Event->Gpe = (USHORT)Number->Number;
    Event->State = (SYSTEM_POWER_STATE)(PowerSystemWorking + Package.Items[1].Number);
    Scope = Event->GpeDevice ? Event->GpeDevice : AmlChild(LbpFirmwareRoot(), "_GPE");
    Level[2] = Edge[2] = Digits[(Event->Gpe >> 4) & 15];
    Level[3] = Edge[3] = Digits[Event->Gpe & 15];
    Event->Method = Scope && Event->Gpe <= MAXUCHAR && (AmlChild(Scope, Level) || AmlChild(Scope, Edge));
    return TRUE;
}

/* The shallowest state all of whose power resources are still on in a sleep */
static DEVICE_POWER_STATE
LbpPoweredState(AML_CONTEXT *Context, AML_NODE *Node, ULONG Sleep)
{
    CHAR Name[] = "_PR0";
    AML_VALUE List;
    ULONG State, I;

    for (State = 0; State < PowerDeviceD3 - PowerDeviceD0; ++State)
    {
        Name[3] = (CHAR)('0' + State);
        if (!LbpValue(Context, Node, Name, &List) || List.Kind != AmlPackage)
            continue;
        for (I = 0; I < List.Size; ++I)
            if (List.Items[I].Kind != AmlReference || !List.Items[I].Object || List.Items[I].Object->Value.Kind != AmlPower ||
                (List.Items[I].Object->Address & MAXUCHAR) < Sleep)
                break;
        if (I == List.Size)
            break;
    }
    return (DEVICE_POWER_STATE)(PowerDeviceD0 + State);
}

/* _SxW; a function has to be able to signal from that state as well */
static BOOLEAN
LbpReadWakeState(AML_CONTEXT *Context, PBUS_DEVICE Device, const BUS_POWER_MAP *Map, ULONG Sleep, PDEVICE_POWER_STATE State)
{
    CHAR Name[] = "_S0W";
    ULONGLONG Value;

    ASSERT(Sleep >= 1 && Sleep <= BUS_DEEPEST_SXW);
    Name[2] = (CHAR)('0' + Sleep);
    Value = LbpInteger(Context, Device->Node, Name, MAXULONGLONG);
    if (Value > BUS_DEEPEST_SXW)
        return FALSE;
    Value = min(Value, PowerDeviceD3 - PowerDeviceD0);
    if (Device->Pci && !Map->Signals[Value])
        return FALSE;
    *State = (DEVICE_POWER_STATE)(PowerDeviceD0 + Value);
    return TRUE;
}

/* The state is named for the sleep itself, for a deeper one, or for a shallower one */
static BOOLEAN
LbpFindWakeState(AML_CONTEXT *Context, PBUS_DEVICE Device, const BUS_POWER_MAP *Map, ULONG Sleep, PDEVICE_POWER_STATE State)
{
    ULONG I;

    for (I = Sleep; Sleep && I <= BUS_DEEPEST_SXW; ++I)
        if (LbpReadWakeState(Context, Device, Map, I, State))
            return TRUE;
    for (I = min(Sleep, BUS_DEEPEST_SXW + 1); I > 1; --I)
        if (LbpReadWakeState(Context, Device, Map, I - 1, State))
            return TRUE;
    return FALSE;
}

/* A function follows the bridge above it, in the next deeper state that it has */
static VOID
LbpFunctionStates(PBUS_DEVICE Device, BUS_POWER_MAP *Map)
{
    ULONG State, I;

    ASSERT(Device->Pci);
    Map->Middle[0] = (Device->PowerAbility & BUS_PMC_D1) != 0;
    Map->Middle[1] = (Device->PowerAbility & BUS_PMC_D2) != 0;
    for (I = 0; I < RTL_NUMBER_OF(Map->Signals); ++I)
        Map->Signals[I] = (Device->PowerAbility & (BUS_PMC_SIGNAL_D0 << I)) != 0;
    if (!Device->PowerAbility)
        return;
    for (State = PowerSystemSleeping1; State <= PowerSystemSleeping3; ++State)
        while (Map->States[State] != PowerDeviceUnspecified && !LbpHasState(Map, Map->States[State]))
            ++Map->States[State];
}

static VOID
LbpFirmwareStates(AML_CONTEXT *Context, PBUS_DEVICE Device, BUS_POWER_MAP *Map)
{
    CHAR List[] = "_PR0", Method[] = "_PS0", Name[] = "_S1D";
    BOOLEAN Lists[4], Methods[4], AnyList = FALSE, AnyMethod = FALSE, Controlled, Named[PowerSystemMaximum] = {FALSE};
    AML_NODE *Node = Device->Node;
    ULONGLONG Value;
    ULONG I, State;

    ASSERT(LbpAmlOwned());
    for (I = 0; I < RTL_NUMBER_OF(Lists); ++I)
    {
        List[3] = Method[3] = (CHAR)('0' + I);
        AnyList |= Lists[I] = AmlChild(Node, List) != NULL;
        AnyMethod |= Methods[I] = AmlChild(Node, Method) != NULL;
    }
    Controlled = !Device->Pci || AnyList || AnyMethod;
    if (Controlled)
    {
        Map->Middle[0] = AnyList ? Lists[1] : Methods[1];
        Map->Middle[1] = AnyList ? Lists[2] : Methods[2];
    }
    /* A function that nobody switches and that has only D0 and D3 follows the bridge, whatever the firmware wants for it */
    Controlled |= Map->Middle[0] | Map->Middle[1];
    for (State = PowerSystemSleeping1; Controlled && State <= PowerSystemSleeping3; ++State)
    {
        if (Map->States[State] == PowerDeviceUnspecified)
            continue;
        Name[2] = (CHAR)('0' + State - PowerSystemWorking);
        Value = LbpInteger(Context, Node, Name, MAXULONGLONG);
        Named[State] = Value <= PowerDeviceD3 - PowerDeviceD0;
        if (Named[State])
            Map->States[State] = (DEVICE_POWER_STATE)(PowerDeviceD0 + Value);
        else if (AnyList)
            Map->States[State] = max(Map->States[State], LbpPoweredState(Context, Node, State - PowerSystemWorking));
    }
    if (!LbpReadWakeEvent(Context, Node, &Map->Event) || Map->States[Map->Event.State] == PowerDeviceUnspecified)
        return;
    Map->SystemWake = Map->Event.State;
    if (!LbpFindWakeState(Context, Device, Map, Map->SystemWake - PowerSystemWorking, &Map->DeviceWake))
    {
        Map->DeviceWake = Map->States[Map->SystemWake];
        Controlled &= !Named[Map->SystemWake];
    }
    if (!Controlled || !LbpHasState(Map, Map->DeviceWake))
        return;
    /* The device is put where it can still signal */
    for (State = PowerSystemSleeping1; State <= PowerSystemSleeping3 && State <= Map->SystemWake; ++State)
        if (Map->States[State] != PowerDeviceUnspecified && !Named[State])
            Map->States[State] = max(Map->States[State], Map->DeviceWake);
}

static VOID
LbpMapPower(PBUS_DEVICE Device, BUS_POWER_MAP *Map)
{
    BUS_HEAP Heap = {0};
    AML_CONTEXT Context;
    PBUS_DEVICE Step;
    ULONG Depth = 0, State, I;

    PAGED_CODE();
    RtlZeroMemory(Map, sizeof(*Map));
    Map->States[PowerSystemWorking] = PowerDeviceD0;
    LbpAcquireAml();
    for (State = PowerSystemSleeping1; State < PowerSystemMaximum; ++State)
        if (LbpSleepOffered((SYSTEM_POWER_STATE)State))
            Map->States[State] = State <= PowerSystemSleeping3 ? PowerDeviceD0 : PowerDeviceD3;
    for (Step = Device; Step; Step = LbpAbove(Step))
        ++Depth;
    /* What a device does in a sleep starts at the top of its branch */
    for (; Depth; --Depth)
    {
        for (Step = Device, I = 1; I < Depth; ++I)
            Step = LbpAbove(Step);
        Map->SystemWake = PowerSystemUnspecified;
        Map->DeviceWake = PowerDeviceUnspecified;
        RtlZeroMemory(&Map->Event, sizeof(Map->Event));
        if (Step->Pci)
            LbpFunctionStates(Step, Map);
        if (!Step->Node)
            continue;
        LbpOpenContext(&Context, &Heap);
        Context.EventDevice = Step->Parent;
        LbpFirmwareStates(&Context, Step, Map);
        LbpFreeHeap(&Heap);
    }
    LbpReleaseAml();
    ASSERT(Map->States[PowerSystemWorking] == PowerDeviceD0);
    ASSERT((Map->SystemWake == PowerSystemUnspecified) == (Map->DeviceWake == PowerDeviceUnspecified));
}

VOID
LbpQueryPower(PBUS_DEVICE Device, PDEVICE_CAPABILITIES Caps)
{
    BUS_POWER_MAP Map;

    ASSERT(!Device->Fdo);
    LbpMapPower(Device, &Map);
    RtlCopyMemory(Caps->DeviceState, Map.States, sizeof(Caps->DeviceState));
    Caps->SystemWake = Map.SystemWake;
    Caps->DeviceWake = Map.DeviceWake;
    Caps->DeviceD1 = Map.Middle[0];
    Caps->DeviceD2 = Map.Middle[1];
    /* The firmware decides from where a device that it knows wakes the system */
    Caps->WakeFromD0 = Device->Node ? Map.DeviceWake == PowerDeviceD0 : Map.Signals[0];
    Caps->WakeFromD1 = Device->Node ? Map.DeviceWake == PowerDeviceD1 : Map.Signals[1];
    Caps->WakeFromD2 = Device->Node ? Map.DeviceWake == PowerDeviceD2 : Map.Signals[2];
    Caps->WakeFromD3 = Device->Node ? Map.DeviceWake == PowerDeviceD3 : Map.Signals[3];
}

/* _DSW hears about the sleep and the state of the device, the older _PSW only whether to wake the system */
VOID
LbpTellWake(PBUS_DEVICE Device, BOOLEAN Enable, SYSTEM_POWER_STATE Sleep, DEVICE_POWER_STATE State)
{
    BUS_HEAP Heap = {0};
    AML_CONTEXT Context;
    AML_VALUE Input[3], Result;
    AML_NODE *Method;
    ULONG Count = RTL_NUMBER_OF(Input);

    ASSERT(LbpAmlOwned());
    ASSERT(Sleep >= PowerSystemWorking && Sleep <= PowerSystemShutdown);
    if (!Device->Node)
        return;
    Method = AmlChild(Device->Node, "_DSW");
    if (!Method)
    {
        Method = AmlChild(Device->Node, "_PSW");
        Count = 1;
    }
    if (!Method)
        return;
    RtlZeroMemory(Input, sizeof(Input));
    Input[0].Kind = Input[1].Kind = Input[2].Kind = AmlInteger;
    Input[0].Number = Enable;
    Input[1].Number = Sleep - PowerSystemWorking;
    Input[2].Number = State == PowerDeviceUnspecified ? 0 : State - PowerDeviceD0;
    LbpOpenContext(&Context, &Heap);
    Context.EventDevice = Device->Parent;
    if (!AmlEvaluate(&Context, Method, Input, Count, &Result))
        DPRINT1("ACPI: %.4s.%.4s failed, error %u\n", Device->Node->Name, Method->Name, Context.Error);
    LbpFreeHeap(&Heap);
}

/* The firmware may have left a device armed */
VOID
LbpResetWake(PBUS_DEVICE Device)
{
    ASSERT(LbpAmlOwned());
    ASSERT(!Device->Fdo);
    if (!Device->Wake.Reset && Device->Node && AmlChild(Device->Node, "_PRW"))
        LbpTellWake(Device, FALSE, PowerSystemWorking, PowerDeviceD0);
    Device->Wake.Reset = TRUE;
}

/* The nearest device on the way up whose event stands for the signal of this one */
static PBUS_DEVICE
LbpWakeSource(PBUS_DEVICE Device, BUS_WAKE_EVENT *Event)
{
    BUS_HEAP Heap = {0};
    AML_CONTEXT Context;
    PBUS_DEVICE Source;
    BOOLEAN Found = FALSE;

    LbpAcquireAml();
    for (Source = Device; Source; Source = LbpAbove(Source))
    {
        if (!Source->Node)
            continue;
        LbpOpenContext(&Context, &Heap);
        Context.EventDevice = Source->Parent;
        Found = LbpReadWakeEvent(&Context, Source->Node, Event) && LbpSleepOffered(Event->State);
        LbpFreeHeap(&Heap);
        if (Found)
            break;
    }
    LbpReleaseAml();
    return Source;
}

/* This waits for the events in progress, so no lock that a notification takes may be held */
static BOOLEAN
LbpPrepareEvent(PBUS_DEVICE Source, const BUS_WAKE_EVENT *Event)
{
    BOOLEAN Ready;

    ASSERT(!LbpAmlOwned());
    KeWaitForSingleObject(&LbpWakeSetup, Executive, KernelMode, FALSE, NULL);
    if (!Source->Wake.Prepared)
    {
        if (!Event->Method)
        {
            /* TODO: a table with a device that an event without a method stands for cannot be unloaded any more */
            LbpAcquireAml();
            if (Source->Node && Source->Node->Table)
                ++Source->Node->Pins;
            LbpReleaseAml();
        }
        Source->Wake.Prepared = LbpPrepareWakeEvent(Event->GpeDevice, Event->Gpe, Event->Method ? NULL : Source->Node);
    }
    Ready = Source->Wake.Prepared;
    KeReleaseMutex(&LbpWakeSetup, FALSE);
    return Ready;
}

/* Brings the function, the firmware and the event in line with whether requests wait */
static VOID
LbpArm(PBUS_DEVICE Device, BOOLEAN Signalled)
{
    BUS_WAKE *Wake = &Device->Wake;
    BOOLEAN Wanted;
    KIRQL Irql;

    PAGED_CODE();
    ASSERT(!LbpAmlOwned());
    KeWaitForSingleObject(&Device->Lock, Executive, KernelMode, FALSE, NULL);
    KeAcquireSpinLock(&LbpWakeLock, &Irql);
    if (Wake->Port && Wake->Port->Wake.Removed)
        LbpEndWaitsLocked(Device, STATUS_NO_SUCH_DEVICE, FALSE);
    Wanted = !IsListEmpty(&Wake->Irps);
    if (Wanted != Wake->Armed)
    {
        KIRQL Level = LbpLockPme();

        if (Wanted)
            InsertTailList(&LbpArmed, &Wake->Link);
        else
            RemoveEntryList(&Wake->Link);
        if (Device->NativePme && Wake->Pmcsr)
            LbpUpdatePorts(Device, PowerSystemUnspecified);
        LbpUnlockPme(Level);
    }
    KeReleaseSpinLock(&LbpWakeLock, Irql);
    if (Wanted != Wake->Armed)
    {
        if (Wanted && Wake->Source && !Wake->Event.Method)
            LbpSwitchWakeEvent(Wake->Event.GpeDevice, Wake->Event.Gpe, TRUE);
        if (Device->Pci)
            LbpSwitchSignal(Device, Wanted, TRUE);
        LbpAcquireAml();
        Wake->Armed = Wanted;
        if (!Wake->Signals)
            LbpTellWake(Device, Wanted, PowerSystemWorking, Signalled && !Wanted ? PowerDeviceD0 : Wake->State);
        LbpReleaseAml();
        if (!Wanted && Wake->Source && !Wake->Event.Method)
            LbpSwitchWakeEvent(Wake->Event.GpeDevice, Wake->Event.Gpe, FALSE);
    }
    else if (Wanted && Wake->Pmcsr)
        LbpSwitchSignal(Device, TRUE, FALSE);
    KeReleaseMutex(&Device->Lock, FALSE);
}

/* The requests that ended have left the list, each still holds the remove lock */
static VOID NTAPI
LbpWakeWorker(PVOID Context)
{
    PBUS_DEVICE Device = Context;
    BUS_WAKE *Wake = &Device->Wake;
    LIST_ENTRY Ended;
    BOOLEAN Signalled, Last;
    PIRP Irp;
    KIRQL Irql;

    InitializeListHead(&Ended);
    KeAcquireSpinLock(&LbpWakeLock, &Irql);
    ASSERT(Wake->Queued);
    ASSERT(!IsListEmpty(&Wake->Ended));
    while (!IsListEmpty(&Wake->Ended))
        InsertTailList(&Ended, RemoveHeadList(&Wake->Ended));
    Signalled = Wake->Signalled;
    Wake->Signalled = Wake->Queued = FALSE;
    KeReleaseSpinLock(&LbpWakeLock, Irql);
    LbpArm(Device, Signalled);
    do
    {
        Irp = CONTAINING_RECORD(RemoveHeadList(&Ended), IRP, Tail.Overlay.ListEntry);
        Last = IsListEmpty(&Ended);
        IoReleaseRemoveLock(&Device->RemoveLock, Irp);
        IoCompleteRequest(Irp, IO_NO_INCREMENT);
    } while (!Last);
}

static VOID
LbpEndWait(PBUS_DEVICE Device, PIRP Irp, NTSTATUS Status)
{
    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);
    ASSERT(!Irp->CancelRoutine);
    if (Device->NativePme && Device->Wake.Pmcsr)
    {
        KIRQL Level = LbpLockPme();

        Device->Wake.PmePending = FALSE;
        Device->Wake.PmeSleep = PowerSystemUnspecified;
        LbpUnlockPme(Level);
    }
    RemoveEntryList(&Irp->Tail.Overlay.ListEntry);
    Irp->IoStatus.Status = Status;
    Irp->IoStatus.Information = 0;
    InsertTailList(&Device->Wake.Ended, &Irp->Tail.Overlay.ListEntry);
    if (!Device->Wake.Queued)
    {
        Device->Wake.Queued = TRUE;
        ExQueueWorkItem(&Device->Wake.Work, DelayedWorkQueue);
    }
}

static VOID NTAPI
LbpCancelWake(PDEVICE_OBJECT Object, PIRP Irp)
{
    PBUS_DEVICE Device = Object->DeviceExtension;
    KIRQL Irql;

    IoReleaseCancelSpinLock(Irp->CancelIrql);
    KeAcquireSpinLock(&LbpWakeLock, &Irql);
    LbpEndWait(Device, Irp, STATUS_CANCELLED);
    KeReleaseSpinLock(&LbpWakeLock, Irql);
}

/* One signal ends every request; one that is being cancelled is left to its cancel routine */
static VOID
LbpEndWaitsLocked(PBUS_DEVICE Device, NTSTATUS Status, BOOLEAN Removed)
{
    BUS_WAKE *Wake = &Device->Wake;
    PLIST_ENTRY Link, Next;

    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);
    Wake->Removed |= Removed;
    for (Link = Wake->Irps.Flink; Link != &Wake->Irps; Link = Next)
    {
        PIRP Irp = CONTAINING_RECORD(Link, IRP, Tail.Overlay.ListEntry);

        Next = Link->Flink;
        if (!IoSetCancelRoutine(Irp, NULL))
            continue;
        if (NT_SUCCESS(Status))
        {
            Wake->Signalled = TRUE;
            PopReportWake(IoGetCurrentIrpStackLocation(Irp)->Parameters.WaitWake.PowerState);
        }
        LbpEndWait(Device, Irp, Status);
    }
}

static VOID
LbpEndWaits(PBUS_DEVICE Device, NTSTATUS Status, BOOLEAN Removed)
{
    KIRQL Irql;

    KeAcquireSpinLock(&LbpWakeLock, &Irql);
    LbpEndWaitsLocked(Device, Status, Removed);
    KeReleaseSpinLock(&LbpWakeLock, Irql);
}

VOID
LbpStopWake(PBUS_DEVICE Device)
{
    LbpEndWaits(Device, STATUS_NO_SUCH_DEVICE, TRUE);
    if (Device->NativePme && Device->Messages.Root)
    {
        KeWaitForSingleObject(&Device->Lock, Executive, KernelMode, FALSE, NULL);
        if (Device->Pme)
            LbpDisconnectPme(Device);
        KeReleaseMutex(&Device->Lock, FALSE);
    }
}

BOOLEAN
LbpWakeStopped(PBUS_DEVICE Device)
{
    BOOLEAN Stopped;
    KIRQL Irql;

    ASSERT(Device->Lock.OwnerThread == KeGetCurrentThread());
    KeAcquireSpinLock(&LbpWakeLock, &Irql);
    Stopped = Device->Wake.Removed;
    KeReleaseSpinLock(&LbpWakeLock, Irql);
    return Stopped;
}

VOID
LbpStartWake(PBUS_DEVICE Device)
{
    KIRQL Irql;

    KeAcquireSpinLock(&LbpWakeLock, &Irql);
    Device->Wake.Removed = FALSE;
    KeReleaseSpinLock(&LbpWakeLock, Irql);
}

static NTSTATUS
LbpInsertWait(PBUS_DEVICE Device, PIRP Irp)
{
    BUS_WAKE *Wake = &Device->Wake;
    NTSTATUS Status = STATUS_PENDING;
    KIRQL Irql;

    KeAcquireSpinLock(&LbpWakeLock, &Irql);
    if (Wake->Removed || (Wake->Port && Wake->Port->Wake.Removed))
        Status = STATUS_NO_SUCH_DEVICE;
    else if (Wake->Signals && !IsListEmpty(&Wake->Irps))
        Status = STATUS_DEVICE_BUSY;
    else
    {
        if (Device->NativePme && Wake->Signals && Wake->Pmcsr)
        {
            KIRQL Level = LbpLockPme();

            ASSERT(!Wake->PmePending);
            Wake->PmeSleep = IoGetCurrentIrpStackLocation(Irp)->Parameters.WaitWake.PowerState;
            if (Wake->Armed)
                LbpUpdatePorts(Device, PowerSystemUnspecified);
            LbpUnlockPme(Level);
        }
        IoMarkIrpPending(Irp);
        InsertTailList(&Wake->Irps, &Irp->Tail.Overlay.ListEntry);
        (void)IoSetCancelRoutine(Irp, LbpCancelWake);
        /* A cancel routine that already runs waits for the lock and ends the request itself */
        if (Irp->Cancel && IoSetCancelRoutine(Irp, NULL))
            LbpEndWait(Device, Irp, STATUS_CANCELLED);
    }
    KeReleaseSpinLock(&LbpWakeLock, Irql);
    return Status;
}

static NTSTATUS
LbpBeginWait(PBUS_DEVICE Device, PIRP Irp)
{
    SYSTEM_POWER_STATE State = IoGetCurrentIrpStackLocation(Irp)->Parameters.WaitWake.PowerState;
    BUS_WAKE *Wake = &Device->Wake;
    BUS_WAKE_EVENT Event = {0};
    BUS_POWER_MAP Map;
    PBUS_DEVICE Source;
    BOOLEAN Signals;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(!Device->Fdo);
    Signals = Device->Pci && (Device->PowerAbility & BUS_PMC_SIGNALS);
    Source = LbpWakeSource(Device, &Event);
    if (Signals)
    {
        if (State <= PowerSystemWorking || State > PowerSystemShutdown)
            return STATUS_INVALID_DEVICE_REQUEST;
    }
    else
    {
        if (Source != Device)
            return Device->Pci ? STATUS_INVALID_DEVICE_STATE : STATUS_NOT_IMPLEMENTED;
        LbpMapPower(Device, &Map);
        if (State > Map.SystemWake || Device->PowerState > Map.DeviceWake)
            return STATUS_INVALID_DEVICE_STATE;
    }
    if (Source && !LbpPrepareEvent(Source, &Event))
    {
        if (!Signals)
            return STATUS_ACPI_INVALID_DATA;
        Source = NULL;
    }
    Status = IoAcquireRemoveLock(&Device->RemoveLock, &Device->Wake);
    if (!NT_SUCCESS(Status))
        return Status;
    KeWaitForSingleObject(&Device->Lock, Executive, KernelMode, FALSE, NULL);
    if (!Wake->Armed)
    {
        if (Signals && Device->NativePme)
        {
            PBUS_DEVICE Step;

            for (Step = Device->Bridge; Step; Step = Step->Bridge)
            {
                if (Step->Wake.ExpressType == PciExpressToPciXBridge)
                {
                    Wake->Proxy = TRUE;
                    Wake->ProxyId = LbpRequester(Step);
                    Wake->SecondaryId = (USHORT)(Step->PciConfig.u.type1.SecondaryBus << 8);
                }
                if (Step->Wake.ExpressType == PciExpressRootPort)
                    Wake->Port = Step;
            }
        }
        Wake->Signals = Signals;
        Wake->Source = Source;
        Wake->Event = Event;
        Wake->State = Signals ? PowerDeviceUnspecified : Map.DeviceWake;
    }
    Status = LbpInsertWait(Device, Irp);
    KeReleaseMutex(&Device->Lock, FALSE);
    if (Status == STATUS_PENDING)
        LbpArm(Device, FALSE);
    IoReleaseRemoveLock(&Device->RemoveLock, &Device->Wake);
    return Status;
}

static VOID NTAPI
LbpWaitWorker(PVOID Context)
{
    PIRP Irp = Context;
    PBUS_DEVICE Device = IoGetCurrentIrpStackLocation(Irp)->DeviceObject->DeviceExtension;
    NTSTATUS Status = LbpBeginWait(Device, Irp);

    if (Status == STATUS_PENDING)
        return;
    IoReleaseRemoveLock(&Device->RemoveLock, Irp);
    Irp->IoStatus.Status = Status;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
}

/* The request holds the remove lock for as long as it is pending */
NTSTATUS
LbpWaitWake(PBUS_DEVICE Device, PIRP Irp)
{
    PWORK_QUEUE_ITEM Work = (PWORK_QUEUE_ITEM)Irp->Tail.Overlay.DriverContext;

    C_ASSERT(sizeof(*Work) <= sizeof(Irp->Tail.Overlay.DriverContext));
    if (KeGetCurrentIrql() == PASSIVE_LEVEL)
        return LbpBeginWait(Device, Irp);
    IoMarkIrpPending(Irp);
    ExInitializeWorkItem(Work, LbpWaitWorker, Irp);
    ExQueueWorkItem(Work, DelayedWorkQueue);
    return STATUS_PENDING;
}

/* The armed device with the next higher address, with its remove lock held; the one before is let go */
static PBUS_DEVICE
LbpNextArmed(PBUS_DEVICE Last)
{
    PBUS_DEVICE Device, Next;
    PLIST_ENTRY Link;
    ULONG_PTR Floor = (ULONG_PTR)Last;
    KIRQL Irql;

    KeAcquireSpinLock(&LbpWakeLock, &Irql);
    do
    {
        Next = NULL;
        for (Link = LbpArmed.Flink; Link != &LbpArmed; Link = Link->Flink)
        {
            Device = CONTAINING_RECORD(Link, BUS_DEVICE, Wake.Link);
            if ((ULONG_PTR)Device > Floor && (!Next || Device < Next))
                Next = Device;
        }
        Floor = (ULONG_PTR)Next;
    } while (Next && !NT_SUCCESS(IoAcquireRemoveLock(&Next->RemoveLock, &LbpArmed)));
    KeReleaseSpinLock(&LbpWakeLock, Irql);
    if (Last)
        IoReleaseRemoveLock(&Last->RemoveLock, &LbpArmed);
    return Next;
}

/* Named: the firmware names this very device, which may have no power to answer with */
VOID
LbpCheckSignal(PBUS_DEVICE Device, BOOLEAN Named)
{
    BOOLEAN Waiting, Signalled;
    KIRQL Irql;

    PAGED_CODE();
    KeAcquireSpinLock(&LbpWakeLock, &Irql);
    Waiting = !IsListEmpty(&Device->Wake.Irps);
    KeReleaseSpinLock(&LbpWakeLock, Irql);
    if (!Waiting)
        return;
    if (Device->Pci)
    {
        KeWaitForSingleObject(&Device->Lock, Executive, KernelMode, FALSE, NULL);
        Signalled = LbpTakeSignal(Device, Named);
        if (Signalled)
            LbpEndWaits(Device, STATUS_SUCCESS, FALSE);
        KeReleaseMutex(&Device->Lock, FALSE);
    }
    else
        LbpEndWaits(Device, STATUS_SUCCESS, FALSE);
}

/* The firmware names the function that signalled, or a bridge above it */
VOID
LbpSignalWake(PBUS_DEVICE Device)
{
    PBUS_DEVICE Next, Step;

    PAGED_CODE();
    if (!NT_SUCCESS(IoAcquireRemoveLock(&Device->RemoveLock, &LbpSleepers)))
        return;
    LbpCheckSignal(Device, TRUE);
    for (Next = LbpNextArmed(NULL); Next; Next = LbpNextArmed(Next))
    {
        if (Next == Device || !Next->Wake.Signals)
            continue;
        for (Step = LbpAbove(Next); Step && Step != Device; Step = LbpAbove(Step))
            ;
        if (Step)
            LbpCheckSignal(Next, FALSE);
    }
    IoReleaseRemoveLock(&Device->RemoveLock, &LbpSleepers);
}

static SYSTEM_POWER_STATE
LbpDeepestWait(PBUS_DEVICE Device)
{
    SYSTEM_POWER_STATE State = PowerSystemUnspecified;
    PLIST_ENTRY Link;
    KIRQL Irql;

    KeAcquireSpinLock(&LbpWakeLock, &Irql);
    for (Link = Device->Wake.Irps.Flink; Link != &Device->Wake.Irps; Link = Link->Flink)
        State = max(State, IoGetCurrentIrpStackLocation(CONTAINING_RECORD(Link, IRP, Tail.Overlay.ListEntry))->Parameters.WaitWake.PowerState);
    KeReleaseSpinLock(&LbpWakeLock, Irql);
    return State;
}

static BOOLEAN
LbpAddSleeper(PBUS_DEVICE Device)
{
    if (!IsListEmpty(&Device->Wake.Sleeper))
        return TRUE;
    if (!NT_SUCCESS(IoAcquireRemoveLock(&Device->RemoveLock, &Device->Wake.Sleeper)))
        return FALSE;
    InsertTailList(&LbpSleepers, &Device->Wake.Sleeper);
    return TRUE;
}

static VOID
LbpSleepPme(SYSTEM_POWER_STATE State)
{
    PBUS_DEVICE Device;
    BOOLEAN Sleeping = State != PowerSystemUnspecified;
    KIRQL Irql = LbpLockPme();

    LbpUpdatePorts(NULL, State);
    for (;;)
    {
        PLIST_ENTRY Link;
        BUS_PME_PORT *Port = NULL;

        for (Link = LbpPmePorts.Flink; Link != &LbpPmePorts; Link = Link->Flink)
        {
            BUS_PME_PORT *Next = CONTAINING_RECORD(Link, BUS_PME_PORT, Link);

            if (Next->Caps.HotPlugCapable && Next->Sleeping != Sleeping)
            {
                Port = Next;
                Port->Sleeping = Sleeping;
                LbpReferencePort(Port);
                break;
            }
        }
        LbpUnlockPme(Irql);
        if (!Port)
            break;
        Device = Port->Device;
        KeWaitForSingleObject(&Device->Lock, Executive, KernelMode, FALSE, NULL);
        if (Device->Pme == Port && Port->Powered && (Sleeping || !Device->Idle.Saved))
            LbpPowerSlot(Port, !Sleeping);
        KeReleaseMutex(&Device->Lock, FALSE);
        LbpReleasePort(Port);
        Irql = LbpLockPme();
    }
    for (Device = LbpNextArmed(NULL); Device; Device = LbpNextArmed(Device))
    {
        if (!Device->Wake.Pmcsr)
            continue;
        KeWaitForSingleObject(&Device->Lock, Executive, KernelMode, FALSE, NULL);
        if (Device->Wake.Armed && Device->Wake.Signals)
            LbpSwitchSignal(Device, TRUE, FALSE);
        KeReleaseMutex(&Device->Lock, FALSE);
    }
}

/*
 * Every device has its state by now: what can end this sleep is left able to, the others are told that they must not.
 * A signal that arrives from here on calls the sleep off: PopReportWake.
 */
VOID
LbpArmSleep(SYSTEM_POWER_STATE State)
{
    BUS_HEAP Heap = {0};
    AML_CONTEXT Context;
    PBUS_DEVICE Device, Source;
    BOOLEAN Allowed;

    PAGED_CODE();
    ASSERT(!LbpAmlOwned());
    ASSERT(State > PowerSystemWorking && State <= PowerSystemShutdown);
    LbpSleepPme(State);
    for (Device = LbpNextArmed(NULL); Device; Device = LbpNextArmed(Device))
    {
        LbpAcquireAml();
        Source = Device->Wake.Armed ? Device->Wake.Source : NULL;
        Allowed = Source && Device->Wake.Event.State >= State && LbpDeepestWait(Device) >= State;
        if (Source && (Allowed || !Device->Wake.Signals) && LbpAddSleeper(Source) && !Source->Wake.Sleeping)
        {
            Source->Wake.Sleeping = Allowed;
            if (Allowed)
            {
                LbpOpenContext(&Context, &Heap);
                Context.EventDevice = Source->Parent;
                if (!NT_SUCCESS(LbpHoldPower(&Context, Source, &Source->Wake.Power)))
                    DPRINT1("ACPI: %.4s has no power to end the sleep with\n", Source->Node->Name);
                LbpFreeHeap(&Heap);
                Source->Wake.Mask = Device->Wake.Event;
                LbpMaskWakeEvent(Source->Wake.Mask.GpeDevice, Source->Wake.Mask.Gpe, TRUE);
            }
            LbpTellWake(Source, Allowed, State, Source->PowerState);
        }
        LbpReleaseAml();
    }
}

/* A device that still waits is told what it was told before the sleep */
VOID
LbpDisarmSleep(VOID)
{
    BUS_HEAP Heap = {0};
    AML_CONTEXT Context;
    PBUS_DEVICE Device;
    BUS_WAKE *Wake;
    BOOLEAN Waits;

    PAGED_CODE();
    ASSERT(!LbpAmlOwned());
    LbpSleepPme(PowerSystemUnspecified);
    while (!IsListEmpty(&LbpSleepers))
    {
        Device = CONTAINING_RECORD(RemoveHeadList(&LbpSleepers), BUS_DEVICE, Wake.Sleeper);
        Wake = &Device->Wake;
        InitializeListHead(&Wake->Sleeper);
        LbpAcquireAml();
        if (Wake->Sleeping)
            LbpMaskWakeEvent(Wake->Mask.GpeDevice, Wake->Mask.Gpe, FALSE);
        Wake->Sleeping = FALSE;
        Waits = Wake->Armed && !Wake->Signals;
        LbpTellWake(Device, Waits, PowerSystemWorking, Waits ? Wake->State : PowerDeviceD0);
        LbpOpenContext(&Context, &Heap);
        Context.EventDevice = Device->Parent;
        LbpDropPower(&Context, &Wake->Power, TRUE);
        LbpFreeHeap(&Heap);
        LbpReleaseAml();
        IoReleaseRemoveLock(&Device->RemoveLock, &Wake->Sleeper);
    }
}
