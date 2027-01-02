/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     PCI capabilities and the power state of a function
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "bus.h"
#include "port.h"

#define PCI_D3HOT_EXIT_MS   10
#define PCI_D3COLD_EXIT_MS  100
#define PCI_PMCSR_STATE     0x0003
#define PCI_PMCSR_SIGNAL    0x0100
#define PCI_PMCSR_STATUS    0x8000

BOOLEAN
LbpFindCapability(PBUS_DEVICE Device, UCHAR Id, PUSHORT Offset)
{
    PCI_CAPABILITIES_HEADER Header;
    USHORT Status;
    UCHAR At;
    ULONG I;

    if (!LbpConfig(Device, FIELD_OFFSET(PCI_COMMON_CONFIG, Status), &Status, sizeof(Status), FALSE) ||
        !(Status & PCI_STATUS_CAPABILITIES_LIST) ||
        !LbpConfig(Device, FIELD_OFFSET(PCI_COMMON_CONFIG, u.type0.CapabilitiesPtr), &At, sizeof(At), FALSE))
        return FALSE;
    for (I = 0; I < (256 - PCI_COMMON_HDR_LENGTH) / sizeof(ULONG); ++I)
    {
        At &= ~3;
        if (At < PCI_COMMON_HDR_LENGTH || !LbpConfig(Device, At, &Header, sizeof(Header), FALSE))
            return FALSE;
        if (Header.CapabilityID == Id)
        {
            *Offset = At;
            return TRUE;
        }
        At = Header.Next;
    }
    return FALSE;
}

VOID
LbpWaitForFunction(ULONG Milliseconds)
{
    LARGE_INTEGER Delay;

    Delay.QuadPart = -10000LL * Milliseconds;
    KeDelayExecutionThread(KernelMode, FALSE, &Delay);
}

/* Both header types: a status register is cleared by the ones written to it, and BIST starts by a write */
static BOOLEAN
LbpRestoreHeader(PBUS_DEVICE Device, PPCI_COMMON_CONFIG Saved)
{
    BOOLEAN Bridge = PCI_CONFIGURATION_TYPE(Saved) == PCI_BRIDGE_TYPE;
    ULONG First = FIELD_OFFSET(PCI_COMMON_CONFIG, u), Offset, Size;
    UCHAR Now[PCI_COMMON_HDR_LENGTH];

    ASSERT(Device->Pci && !Device->Fdo);
    if (!Bridge && PCI_CONFIGURATION_TYPE(Saved) != PCI_DEVICE_TYPE)
        return TRUE;
    if (!LbpConfig(Device, 0, Now, sizeof(Now), FALSE))
        return FALSE;
    if (!RtlEqualMemory(Now, Saved, FIELD_OFFSET(PCI_COMMON_CONFIG, Command)))
        return FALSE;
    for (Offset = First; Offset < PCI_COMMON_HDR_LENGTH; Offset += sizeof(ULONG))
    {
        Size = Bridge && Offset == FIELD_OFFSET(PCI_COMMON_CONFIG, u.type1.IOBase) ? sizeof(USHORT) : sizeof(ULONG);
        if (!RtlEqualMemory(Now + Offset, (PUCHAR)Saved + Offset, Size) &&
            !LbpConfig(Device, Offset, (PUCHAR)Saved + Offset, Size, TRUE))
            return FALSE;
    }
    Offset = FIELD_OFFSET(PCI_COMMON_CONFIG, CacheLineSize);
    return RtlEqualMemory(Now + Offset, (PUCHAR)Saved + Offset, sizeof(USHORT)) ||
           LbpConfig(Device, Offset, (PUCHAR)Saved + Offset, sizeof(USHORT), TRUE);
}

/* The link and the payload size of a function are lost with its power; the registers of the second generation came with version 2 */
static BOOLEAN
LbpMoveControls(PBUS_DEVICE Device, BOOLEAN Restore)
{
    static const UCHAR Offsets[] =
    {
        FIELD_OFFSET(PCI_EXPRESS_CAPABILITY, DeviceControl), FIELD_OFFSET(PCI_EXPRESS_CAPABILITY, LinkControl),
        FIELD_OFFSET(PCI_EXPRESS_CAPABILITY, LinkControl2), FIELD_OFFSET(PCI_EXPRESS_CAPABILITY, DeviceControl2),
    };
    BUS_FUNCTION_POWER *Idle = &Device->Idle;
    PCI_EXPRESS_CAPABILITIES_REGISTER Kind;
    ULONG I, Count;

    C_ASSERT(RTL_NUMBER_OF(Offsets) == RTL_NUMBER_OF(Idle->Controls));
    ASSERT(Device->Lock.OwnerThread == KeGetCurrentThread());
    ASSERT(!Restore || Idle->Saved);
    if (!Restore && !LbpFindCapability(Device, PCI_CAPABILITY_ID_PCI_EXPRESS, &Idle->Express))
        Idle->Express = 0;
    if (!Idle->Express)
        return TRUE;
    ASSERT(Idle->Express >= PCI_COMMON_HDR_LENGTH && Idle->Express <= 256 - sizeof(ULONG));
    if (!LbpConfig(Device, Idle->Express + FIELD_OFFSET(PCI_EXPRESS_CAPABILITY, ExpressCapabilities), &Kind, sizeof(Kind), FALSE))
        return FALSE;
    Count = !Device->NativeExpress ? 1 : Kind.CapabilityVersion < 2 ? 2 : RTL_NUMBER_OF(Offsets);
    if (Restore && Idle->ControlCount != Count)
        return FALSE;
    if (!Restore)
        Idle->ControlCount = (UCHAR)Count;
    ASSERT(Count <= RTL_NUMBER_OF(Idle->Controls));
    for (I = 0; I < Count; ++I)
    {
        if (Restore && Offsets[I] == FIELD_OFFSET(PCI_EXPRESS_CAPABILITY, LinkControl) && LbpPhysicalLink(Device))
        {
            if (!Device->RestoreLink)
                Device->SavedLink = Idle->Controls[I];
            Device->RestoreLink = TRUE;
            continue;
        }
        if (Idle->Express + Offsets[I] > sizeof(PCI_COMMON_CONFIG) - sizeof(USHORT) ||
            !LbpConfig(Device, Idle->Express + Offsets[I], &Idle->Controls[I], sizeof(USHORT), Restore))
            return FALSE;
    }
    return TRUE;
}

VOID
LbpLimitPayload(PBUS_DEVICE Bus)
{
    PBUS_DEVICE Port = Bus->Bridge;
    PCI_EXPRESS_DEVICE_CAPABILITIES_REGISTER Limits;
    PCI_EXPRESS_DEVICE_CONTROL_REGISTER Control, Read;
    ULONG Size = MaxPayload4096Bytes;
    PLIST_ENTRY Link;
    USHORT Offset;

    PAGED_CODE();
    ASSERT(Bus->Pci && Bus->Fdo && Bus->NativeExpress);
    ASSERT(Bus->Lock.OwnerThread == KeGetCurrentThread());
    ASSERT(Port && Port->Wake.ExpressType == PciExpressRootPort);
    ASSERT(Port->Lock.OwnerThread == KeGetCurrentThread());
    if (!Port->Started || Port->PowerLost || Port->Idle.Saved || Port->Quiet || Port->SlotBlocked || LbpBootPath(Port))
        return;
    for (Link = Bus->Children.Flink; Link != &Bus->Children; Link = Link->Flink)
    {
        PBUS_DEVICE Child = CONTAINING_RECORD(Link, BUS_DEVICE, Link);

        ASSERT(Child->Parent == Bus);
        ASSERT(Child->Self->Flags & DO_DEVICE_INITIALIZING);
        ASSERT(!Child->Started && !Child->Reported);
        if (PCI_CONFIGURATION_TYPE(&Child->PciConfig) != PCI_DEVICE_TYPE ||
            (Child->Wake.ExpressType != PciExpressEndpoint && Child->Wake.ExpressType != PciExpressLegacyEndpoint) ||
            !LbpFindCapability(Child, PCI_CAPABILITY_ID_PCI_EXPRESS, &Offset) ||
            !LbpConfig(Child, Offset + FIELD_OFFSET(PCI_EXPRESS_CAPABILITY, DeviceCapabilities), &Limits, sizeof(Limits), FALSE) ||
            Limits.MaxPayloadSizeSupported > MaxPayload4096Bytes)
            return;
        Size = min(Size, Limits.MaxPayloadSizeSupported);
    }
    if (!LbpFindCapability(Port, PCI_CAPABILITY_ID_PCI_EXPRESS, &Offset))
        return;
    Offset += FIELD_OFFSET(PCI_EXPRESS_CAPABILITY, DeviceControl);
    if (!LbpConfig(Port, Offset, &Control, sizeof(Control), FALSE) || Control.MaxPayloadSize > MaxPayload4096Bytes ||
        Control.MaxPayloadSize <= Size)
        return;
    Control.MaxPayloadSize = Size;
    if (!LbpConfig(Port, Offset, &Control, sizeof(Control), TRUE) || !LbpConfig(Port, Offset, &Read, sizeof(Read), FALSE) ||
        Read.MaxPayloadSize != Size)
        DPRINT1("PCI: root port %02lx:%lx did not accept a payload of %u bytes\n", Port->BusNumber, Port->Address, 128U << Size);
}

/* A function drops a packet that is larger than it is set to receive, so it takes what the bridge above it is set to send */
VOID
LbpMatchPayload(PBUS_DEVICE Device)
{
    PCI_EXPRESS_DEVICE_CAPABILITIES_REGISTER Limits;
    PCI_EXPRESS_DEVICE_CONTROL_REGISTER Above, Control;
    USHORT BridgeOffset, Offset;

    PAGED_CODE();
    ASSERT(Device->Pci && !Device->Fdo);
    if (!Device->Bridge || !LbpFindCapability(Device->Bridge, PCI_CAPABILITY_ID_PCI_EXPRESS, &BridgeOffset) ||
        !LbpFindCapability(Device, PCI_CAPABILITY_ID_PCI_EXPRESS, &Offset) ||
        !LbpConfig(Device->Bridge, BridgeOffset + FIELD_OFFSET(PCI_EXPRESS_CAPABILITY, DeviceControl), &Above, sizeof(Above), FALSE) ||
        !LbpConfig(Device, Offset + FIELD_OFFSET(PCI_EXPRESS_CAPABILITY, DeviceCapabilities), &Limits, sizeof(Limits), FALSE) ||
        !LbpConfig(Device, Offset + FIELD_OFFSET(PCI_EXPRESS_CAPABILITY, DeviceControl), &Control, sizeof(Control), FALSE) ||
        Control.MaxPayloadSize == Above.MaxPayloadSize)
        return;
    if (Limits.MaxPayloadSizeSupported < Above.MaxPayloadSize)
    {
        /* A new function keeps its smaller payload without changing a running hierarchy. */
        DPRINT1("PCI: %02lx:%02x.%u receives at most %u bytes, but the bridge above it sends up to %u\n", Device->BusNumber,
                Device->SlotNumber.u.bits.DeviceNumber, Device->SlotNumber.u.bits.FunctionNumber,
                128U << Limits.MaxPayloadSizeSupported, 128U << Above.MaxPayloadSize);
        return;
    }
    Control.MaxPayloadSize = Above.MaxPayloadSize;
    if (!LbpConfig(Device, Offset + FIELD_OFFSET(PCI_EXPRESS_CAPABILITY, DeviceControl), &Control, sizeof(Control), TRUE))
        DPRINT1("PCI: %02lx:%02x.%u keeps its payload size\n", Device->BusNumber, Device->SlotNumber.u.bits.DeviceNumber,
                Device->SlotNumber.u.bits.FunctionNumber);
}

/* A function that lost its power answers after 100 ms at the earliest and may take a second */
static BOOLEAN
LbpAwaitFunction(PBUS_DEVICE Device)
{
    USHORT Vendor;
    ULONG I;

    if (Device->PowerLost)
        LbpWaitForFunction(PCI_D3COLD_EXIT_MS);
    for (I = 0; I < PCI_READY_MS / PCI_READY_POLL_MS; ++I)
    {
        if (LbpConfig(Device, 0, &Vendor, sizeof(Vendor), FALSE) && Vendor != PCI_INVALID_VENDORID && Vendor != PCI_RETRY_VENDORID)
            return TRUE;
        LbpWaitForFunction(PCI_READY_POLL_MS);
    }
    DPRINT1("PCI: %02lx:%02x.%u does not come back to D0\n", Device->BusNumber, Device->SlotNumber.u.bits.DeviceNumber,
            Device->SlotNumber.u.bits.FunctionNumber);
    return FALSE;
}

/* A function without the capability, or without the state, stays in D0 as far as the bus is concerned */
static BOOLEAN
LbpChangeState(PBUS_DEVICE Device, USHORT Offset, DEVICE_POWER_STATE State, PBOOLEAN Changed)
{
    USHORT Control, Next = (USHORT)(State - PowerDeviceD0);
    PCI_PM_CAPABILITY Capability;

    if (!LbpConfig(Device, Offset, &Capability, sizeof(Capability), FALSE))
        return FALSE;
    Control = Capability.PMCSR.AsUSHORT;
    if ((State == PowerDeviceD1 && !Capability.PMC.Capabilities.Support.D1) ||
        (State == PowerDeviceD2 && !Capability.PMC.Capabilities.Support.D2))
        return TRUE;
    /* From a sleeping state there is only a deeper one or D0 */
    if (Next == (Control & PCI_PMCSR_STATE) || (Next && Next < (Control & PCI_PMCSR_STATE)))
        return TRUE;
    Control = (Control & ~(PCI_PMCSR_STATE | PCI_PMCSR_STATUS)) | Next;
    if (!LbpConfig(Device, Offset + FIELD_OFFSET(PCI_PM_CAPABILITY, PMCSR), &Control, sizeof(Control), TRUE))
        return FALSE;
    *Changed = TRUE;
    return TRUE;
}

BOOLEAN
LbpWriteState(PBUS_DEVICE Device, DEVICE_POWER_STATE State, PBOOLEAN Changed)
{
    USHORT Offset;
    BOOLEAN Success;
    KIRQL Irql;

    ASSERT(State >= PowerDeviceD0 && State <= PowerDeviceD3);
    *Changed = FALSE;
    if (!LbpFindCapability(Device, PCI_CAPABILITY_ID_POWER_MANAGEMENT, &Offset))
        return TRUE;
    Irql = Device->Wake.Pmcsr ? LbpLockPme() : PASSIVE_LEVEL;
    Success = LbpChangeState(Device, Offset, State, Changed);
    if (Device->Wake.Pmcsr)
        LbpUnlockPme(Irql);
    if (*Changed)
        LbpWaitForFunction(PCI_D3HOT_EXIT_MS);
    return Success;
}

VOID
LbpReadPowerAbility(PBUS_DEVICE Device)
{
    USHORT Offset;

    ASSERT(Device->Pci && !Device->Fdo);
    if (!LbpFindCapability(Device, PCI_CAPABILITY_ID_POWER_MANAGEMENT, &Offset) ||
        !LbpConfig(Device, Offset + FIELD_OFFSET(PCI_PM_CAPABILITY, PMC), &Device->PowerAbility, sizeof(Device->PowerAbility), FALSE))
        Device->PowerAbility = 0;
    else if (Device->NativePme && Offset <= sizeof(PCI_COMMON_CONFIG) - sizeof(PCI_PM_CAPABILITY))
        Device->Wake.Pmcsr = Offset + FIELD_OFFSET(PCI_PM_CAPABILITY, PMCSR);
    if (Device->PowerAbility && Device->Bridge && Device->Parent)
    {
        ASSERT(Device->Parent->Lock.OwnerThread == KeGetCurrentThread());
        ASSERT(!Device->Reported && !Device->Started);
        if (Device->Parent->Started)
            return;
        KeWaitForSingleObject(&Device->Bridge->Lock, Executive, KernelMode, FALSE, NULL);
        Device->Idle.Rediscovered = Device->Bridge->Idle.LastTransition == LastDStateTransitionD3hot;
        KeReleaseMutex(&Device->Bridge->Lock, FALSE);
    }
}

static BOOLEAN
LbpReadSignal(PBUS_DEVICE Device, PUSHORT Offset, PUSHORT Control)
{
    ASSERT(Device->Lock.OwnerThread == KeGetCurrentThread());
    if (Device->Wake.Pmcsr)
        *Offset = Device->Wake.Pmcsr;
    else
    {
        if (!Device->PowerAbility || !LbpFindCapability(Device, PCI_CAPABILITY_ID_POWER_MANAGEMENT, Offset))
            return FALSE;
        *Offset += FIELD_OFFSET(PCI_PM_CAPABILITY, PMCSR);
    }
    return LbpConfig(Device, *Offset, Control, sizeof(*Control), FALSE) && *Control != MAXUSHORT;
}

/* Clear: a signal from before the function was armed, or from the one that is over, means nothing any more */
VOID
LbpSwitchSignal(PBUS_DEVICE Device, BOOLEAN Enable, BOOLEAN Clear)
{
    USHORT Offset, Control;
    BOOLEAN Success = TRUE;
    KIRQL Irql = Device->Wake.Pmcsr ? LbpLockPme() : PASSIVE_LEVEL;

    if (Enable && Device->Wake.Pmcsr && Device->Wake.Signals)
        Enable = LbpPmeAllowed(Device);
    if (LbpReadSignal(Device, &Offset, &Control))
    {
        Control = (Control & ~(PCI_PMCSR_SIGNAL | PCI_PMCSR_STATUS)) | (Enable ? PCI_PMCSR_SIGNAL : 0) | (Clear ? PCI_PMCSR_STATUS : 0);
        Success = LbpConfig(Device, Offset, &Control, sizeof(Control), TRUE);
    }
    if (Device->Wake.Pmcsr)
        LbpUnlockPme(Irql);
    if (!Success)
        DPRINT1("PCI: %02lx:%02x.%u keeps its wake signal as it was\n", Device->BusNumber,
                Device->SlotNumber.u.bits.DeviceNumber, Device->SlotNumber.u.bits.FunctionNumber);
}

/* What the firmware says about a function counts where the function has no say, or no power to say it */
BOOLEAN
LbpTakeSignal(PBUS_DEVICE Device, BOOLEAN Named)
{
    USHORT Offset, Control;
    KIRQL Irql = Device->Wake.Pmcsr ? LbpLockPme() : PASSIVE_LEVEL;

    if (LbpReadSignal(Device, &Offset, &Control))
    {
        Named = !!(Control & PCI_PMCSR_STATUS);
        if (Named)
            (void)LbpConfig(Device, Offset, &Control, sizeof(Control), TRUE);
    }
    if (Device->Wake.Pmcsr)
        LbpUnlockPme(Irql);
    return Named;
}

/* A function is started in D0, whatever state its last driver or the firmware left it in */
NTSTATUS
LbpWakeFunction(PBUS_DEVICE Device)
{
    BOOLEAN Lost = FALSE, Changed;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(Device->Pci && !Device->Fdo);
    if (Device->Node && Device->PowerState > PowerDeviceD0)
    {
        Status = LbpSetPower(Device, PowerDeviceD0, FALSE);
        if (!NT_SUCCESS(Status))
            return Status;
        ASSERT(Device->PowerState == PowerDeviceD0);
        if (!LbpAwaitFunction(Device))
            return STATUS_DEVICE_CONFIGURATION_ERROR;
        Lost = TRUE;
    }
    if (Device->Idle.Rediscovered && !Device->Idle.Saved)
    {
        USHORT Offset, Control;
        KIRQL Irql;
        BOOLEAN Read;

        ASSERT(Device->Lock.OwnerThread == KeGetCurrentThread());
        ASSERT(!Device->HotPlugged);
        Irql = Device->Wake.Pmcsr ? LbpLockPme() : PASSIVE_LEVEL;
        Read = LbpReadSignal(Device, &Offset, &Control);
        if (Device->Wake.Pmcsr)
            LbpUnlockPme(Irql);
        if (!Read)
            return STATUS_DEVICE_CONFIGURATION_ERROR;
        if ((Control & PCI_PMCSR_STATE) == PowerDeviceD3 - PowerDeviceD0)
        {
            /* The new PDO has no MSI-X mapping and D3hot permits only configuration access. */
            ASSERT(!Device->Idle.Slept);
            if (!LbpMoveControls(Device, FALSE))
                return STATUS_DEVICE_CONFIGURATION_ERROR;
            RtlCopyMemory(Device->Idle.Header, &Device->PciConfig, sizeof(Device->Idle.Header));
            Device->Idle.Saved = TRUE;
        }
    }
    if (!LbpWriteState(Device, PowerDeviceD0, &Changed) ||
        ((Lost || Changed) && !LbpRestoreHeader(Device, &Device->PciConfig)) ||
        (Device->Idle.Saved && !LbpMoveControls(Device, TRUE)))
        return STATUS_DEVICE_CONFIGURATION_ERROR;
    Device->Idle.Rediscovered = FALSE;
    Device->Idle.Saved = Device->Idle.Slept = Device->PowerLost = FALSE;
    return STATUS_SUCCESS;
}

static NTSTATUS
LbpResumeFunction(PBUS_DEVICE Device)
{
    PPCI_COMMON_CONFIG Saved = (PPCI_COMMON_CONFIG)Device->Idle.Header;
    BOOLEAN Changed;
    NTSTATUS Status;

    if (Device->Node)
    {
        Status = LbpSetPower(Device, PowerDeviceD0, FALSE);
        if (!NT_SUCCESS(Status))
            return Status;
    }
    if (Device->Idle.Saved)
    {
        if (!LbpAwaitFunction(Device) || !LbpWriteState(Device, PowerDeviceD0, &Changed) || !LbpRestoreHeader(Device, Saved) ||
            !LbpMoveControls(Device, TRUE) ||
            !LbpConfig(Device, FIELD_OFFSET(PCI_COMMON_CONFIG, Command), &Saved->Command, sizeof(Saved->Command), TRUE))
            return STATUS_DEVICE_CONFIGURATION_ERROR;
        Device->Idle.Saved = Device->Idle.Slept = FALSE;
        if (Device->Wake.Armed)
            LbpSwitchSignal(Device, TRUE, FALSE);
    }
    Device->PowerLost = FALSE;
    return LbpRestoreMessages(Device);
}

/* A function that was pulled out has nothing to keep */
static VOID
LbpSaveFunction(PBUS_DEVICE Device)
{
    PPCI_COMMON_CONFIG Saved = (PPCI_COMMON_CONFIG)Device->Idle.Header;

    ASSERT(!Device->Idle.Saved && !Device->Idle.Slept);
    LbpSaveMessages(Device);
    Device->Idle.Saved = LbpConfig(Device, 0, Saved, sizeof(Device->Idle.Header), FALSE) &&
                         Saved->VendorID != PCI_INVALID_VENDORID && LbpMoveControls(Device, FALSE);
}

/* Before the function loses its registers without its driver having put it to sleep */
VOID
LbpHoldFunction(PBUS_DEVICE Device)
{
    ASSERT(Device->Lock.OwnerThread == KeGetCurrentThread());
    if (Device->Idle.Saved)
        return;
    LbpSaveFunction(Device);
    Device->Idle.Slept = Device->Idle.Saved;
    if (Device->Idle.Slept && Device->Pme && Device->Pme->Aer)
        LbpPowerAer(Device, FALSE);
}

NTSTATUS
LbpReturnFunction(PBUS_DEVICE Device)
{
    NTSTATUS Status;

    ASSERT(Device->Lock.OwnerThread == KeGetCurrentThread());
    ASSERT(!Device->Idle.Slept || Device->Idle.Saved);
    if (!Device->Idle.Slept)
        return STATUS_SUCCESS;
    Status = LbpResumeFunction(Device);
    if (NT_SUCCESS(Status) && Device->Pme && Device->Pme->Aer)
        LbpPowerAer(Device, TRUE);
    ASSERT(!NT_SUCCESS(Status) || !Device->Idle.Slept);
    return Status;
}

/* A bridge without a driver forwards nothing when it goes to sleep; the next start enables it again */
static BOOLEAN
LbpQuietBridge(PBUS_DEVICE Device)
{
    USHORT Command, Quiet;

    ASSERT(Device->Lock.OwnerThread == KeGetCurrentThread());
    ASSERT(PCI_CONFIGURATION_TYPE(&Device->PciConfig) == PCI_BRIDGE_TYPE);
    if (!LbpConfig(Device, FIELD_OFFSET(PCI_COMMON_CONFIG, Command), &Command, sizeof(Command), FALSE) || Command == MAXUSHORT)
        return TRUE;
    Quiet = Command & ~(LBP_DECODES | PCI_ENABLE_BUS_MASTER);
    return Quiet == Command || LbpWriteCommand(Device, Quiet, LBP_DECODES);
}

static NTSTATUS
LbpSuspendFunction(PBUS_DEVICE Device, DEVICE_POWER_STATE State, BOOLEAN Cold)
{
    NTSTATUS Status = STATUS_SUCCESS;
    BOOLEAN Changed;

    if (!Device->Started && PCI_CONFIGURATION_TYPE(&Device->PciConfig) == PCI_BRIDGE_TYPE && !LbpQuietBridge(Device))
        return STATUS_DEVICE_CONFIGURATION_ERROR;
    /* The driver went on using the function after the system request, so what that saved is out of date; on a quiet link it did not */
    if (Device->Idle.Slept && Device->Quiet)
        Device->Idle.Slept = FALSE;
    else if (Device->Idle.Slept)
        Device->Idle.Saved = Device->Idle.Slept = Device->Messages.SavedValid = FALSE;
    if (!Device->Idle.Saved)
        LbpSaveFunction(Device);
    if (Device->Idle.Saved && !LbpWriteState(Device, State, &Changed))
        return STATUS_DEVICE_CONFIGURATION_ERROR;
    if (Device->Node)
        Status = LbpSetPower(Device, State, Cold);
    if (NT_SUCCESS(Status) && State == PowerDeviceD3)
        Device->Idle.LastTransition = Device->PowerLost ? LastDStateTransitionD3cold : LastDStateTransitionD3hot;
    return Status;
}

/* Whether the bus behind a bridge that is back was to be scanned in the meantime */
static BOOLEAN
LbpTakeSkippedScan(PBUS_DEVICE Device)
{
    BOOLEAN Skipped = Device->Idle.ScanSkipped;

    ASSERT(Device->Lock.OwnerThread == KeGetCurrentThread());
    if (!Skipped || !LbpAwake(Device) || Device->Idle.Slept)
        return FALSE;
    Device->Idle.ScanSkipped = FALSE;
    return TRUE;
}

NTSTATUS
LbpSetFunctionPower(PBUS_DEVICE Device, DEVICE_POWER_STATE State, POWER_ACTION Action)
{
    NTSTATUS Status;
    BOOLEAN Scan;

    PAGED_CODE();
    ASSERT(Device->Pci && !Device->Fdo);
    if (State < PowerDeviceD0 || State > PowerDeviceD3)
        return STATUS_INVALID_PARAMETER;
    /* The debugger talks through this function whatever its driver wants */
    if (State != PowerDeviceD0 && LbpDebuggerPath(Device))
        return STATUS_SUCCESS;
    KeWaitForSingleObject(&Device->Lock, Executive, KernelMode, FALSE, NULL);
    if (State == PowerDeviceD0)
        Status = LbpResumeFunction(Device);
    else
    {
        if (Device->Pme && Action == PowerActionNone)
            LbpPowerPme(Device, FALSE);
        else if (Device->Pme)
        {
            if (Device->Pme->Aer)
                LbpPowerAer(Device, FALSE);
            if (Device->Pme->Caps.HotPlugCapable)
                LbpPowerSlot(Device->Pme, FALSE);
        }
        Status = LbpSuspendFunction(Device, State, State == PowerDeviceD3 && Device->Idle.ColdEnabled && Action == PowerActionNone);
    }
    if (Device->Pme && (State == PowerDeviceD0 ? NT_SUCCESS(Status) : !NT_SUCCESS(Status)))
        LbpPowerPme(Device, TRUE);
    ASSERT(!NT_SUCCESS(Status) || State != PowerDeviceD0 || (!Device->Idle.Saved && !Device->PowerLost));
    Scan = LbpTakeSkippedScan(Device);
    KeReleaseMutex(&Device->Lock, FALSE);
    if (Scan)
        IoInvalidateDeviceRelations(Device->Self, BusRelations);
    if (NT_SUCCESS(Status) && State == PowerDeviceD0 && LbpPhysicalLink(Device))
        LbpUpdateLinkPower(Device);
    return Status;
}

/* A function that its driver leaves in D0 loses as much in a sleep as one that is switched off; S1 keeps everything */
NTSTATUS
LbpSetFunctionSystem(PBUS_DEVICE Device, SYSTEM_POWER_STATE State)
{
    NTSTATUS Status = STATUS_SUCCESS;
    BOOLEAN Scan;

    PAGED_CODE();
    ASSERT(Device->Pci && !Device->Fdo);
    KeWaitForSingleObject(&Device->Lock, Executive, KernelMode, FALSE, NULL);
    if (State == PowerSystemWorking)
    {
        Status = LbpReturnFunction(Device);
        if (Device->Pme && NT_SUCCESS(Status) && !Device->Idle.Saved)
            LbpPowerPme(Device, TRUE);
    }
    else if (State >= PowerSystemSleeping2 && State <= PowerSystemHibernate)
        LbpHoldFunction(Device);
    Scan = LbpTakeSkippedScan(Device);
    KeReleaseMutex(&Device->Lock, FALSE);
    if (Scan)
        IoInvalidateDeviceRelations(Device->Self, BusRelations);
    if (NT_SUCCESS(Status) && State == PowerSystemWorking && LbpPhysicalLink(Device))
        LbpUpdateLinkPower(Device);
    return Status;
}

static VOID NTAPI
LbpEnableCold(PVOID Context, BOOLEAN Support)
{
    ((PBUS_DEVICE)Context)->Idle.ColdEnabled = Support;
}

static NTSTATUS NTAPI
LbpIdleWake(PVOID Context, SYSTEM_POWER_STATE State, PDEVICE_WAKE_DEPTH Depth)
{
    BOOLEAN Cold;

    if (State != PowerSystemWorking)
        return STATUS_NOT_IMPLEMENTED;
    LbpQueryIdlePower(Context, Depth, &Cold);
    return STATUS_SUCCESS;
}

static NTSTATUS NTAPI
LbpColdCapable(PVOID Context, PBOOLEAN Supported)
{
    DEVICE_WAKE_DEPTH Depth;

    LbpQueryIdlePower(Context, &Depth, Supported);
    return STATUS_SUCCESS;
}

static NTSTATUS NTAPI
LbpColdDriver(PVOID Context, PBOOLEAN Supported)
{
    UNREFERENCED_PARAMETER(Context);
    *Supported = TRUE;
    return STATUS_SUCCESS;
}

static VOID NTAPI
LbpLastTransition(PVOID Context, PD3COLD_LAST_TRANSITION_STATUS Status)
{
    *Status = ((PBUS_DEVICE)Context)->Idle.LastTransition;
}

NTSTATUS
LbpQueryCold(PBUS_DEVICE Device, PIO_STACK_LOCATION Stack, PINTERFACE_REFERENCE Reference, PINTERFACE_DEREFERENCE Dereference)
{
    PD3COLD_SUPPORT_INTERFACE Interface = (PVOID)Stack->Parameters.QueryInterface.Interface;

    PAGED_CODE();
    ASSERT(Device->Pci && !Device->Fdo);
    if (!Interface || Stack->Parameters.QueryInterface.Size < sizeof(*Interface) ||
        Stack->Parameters.QueryInterface.Version < D3COLD_SUPPORT_INTERFACE_VERSION)
        return STATUS_NOT_SUPPORTED;
    Interface->Size = sizeof(*Interface);
    Interface->Version = D3COLD_SUPPORT_INTERFACE_VERSION;
    Interface->Context = Device;
    Interface->InterfaceReference = Reference;
    Interface->InterfaceDereference = Dereference;
    Interface->SetD3ColdSupport = LbpEnableCold;
    Interface->GetIdleWakeInfo = LbpIdleWake;
    Interface->GetD3ColdCapability = LbpColdCapable;
    Interface->GetBusDriverD3ColdSupport = LbpColdDriver;
    Interface->GetLastTransitionStatus = LbpLastTransition;
    Reference(Device);
    return STATUS_SUCCESS;
}
