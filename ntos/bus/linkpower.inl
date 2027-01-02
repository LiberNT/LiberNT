/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Negotiate and restore link power across the PCI bus list
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <libernt/drivers/acpi/acpi.h>

#define LBP_FADT_NO_ASPM (1u << 4)
#define LBP_L1_SS_ID 0x001e
#define LBP_ASPM_L12 (1u << 2)
#define LBP_ASPM_L11 (1u << 3)
#define LBP_LINK_DISABLE (1u << 4)
#define LBP_LINK_RETRAIN (1u << 5)
#define LBP_LINK_COMMON (1u << 6)
#define LBP_LINK_CLOCK (1u << 8)
#define LBP_LINK_ASPM (L0sEntrySupport | L1EntrySupport)

typedef struct _BUS_LINK_END
{
    PBUS_DEVICE Device;
    USHORT Express, Control, Target;
    PCI_EXPRESS_LINK_CAPABILITIES_REGISTER Caps;
    PCI_EXPRESS_LINK_STATUS_REGISTER Status;
    USHORT Substates;
    ULONG SubControl;
    BOOLEAN L11;
} BUS_LINK_END;

typedef struct _BUS_LINK
{
    BUS_LINK_END End[1 + PCI_MAX_FUNCTION];
    ULONG Count;
    BOOLEAN Inserted, Restore;
} BUS_LINK;

static BOOLEAN LbpLinkAllowed;
static PVOID LbpLinkWatch;

static BOOLEAN
LbpLinkIdentity(PBUS_DEVICE Device)
{
    USHORT Id[2];

    ASSERT(Device->Lock.OwnerThread == KeGetCurrentThread());
    ASSERT(Device->Parent->Lock.OwnerThread == KeGetCurrentThread());
    return !Device->Absent && !Device->Missing && !LbpWakeStopped(Device) && LbpConfig(Device, 0, Id, sizeof(Id), FALSE) &&
           Id[0] == Device->PciConfig.VendorID && Id[1] == Device->PciConfig.DeviceID;
}

static BOOLEAN
LbpReadLinkStatus(BUS_LINK_END *End)
{
    ULONG Offset = End->Express + FIELD_OFFSET(PCI_EXPRESS_CAPABILITY, LinkStatus);

    return LbpConfig(End->Device, Offset, &End->Status, sizeof(End->Status), FALSE) &&
           End->Status.AsUSHORT != MAXUSHORT && End->Status.LinkSpeed && End->Status.LinkWidth &&
           !End->Status.LinkTraining && (!End->Caps.DataLinkLayerActiveReportingCapable || End->Status.DataLinkLayerActive);
}

static BOOLEAN
LbpLinkLive(BUS_LINK *Link)
{
    if (!LbpReadLinkStatus(&Link->End[0]))
        return FALSE;
    for (ULONG I = 0; I < Link->Count; ++I)
    {
        if (!LbpLinkIdentity(Link->End[I].Device))
            return FALSE;
    }
    return LbpReadLinkStatus(&Link->End[0]);
}

static BOOLEAN
LbpReadLinkCaps(BUS_LINK_END *End)
{
    ULONG Offset = End->Express + FIELD_OFFSET(PCI_EXPRESS_CAPABILITY, LinkCapabilities);

    return LbpConfig(End->Device, Offset, &End->Caps, sizeof(End->Caps), FALSE) && End->Caps.AsULONG != MAXULONG;
}

static BOOLEAN
LbpReadLinkControl(BUS_LINK_END *End)
{
    USHORT Value;
    ULONG Offset = End->Express + FIELD_OFFSET(PCI_EXPRESS_CAPABILITY, LinkControl);

    if (!LbpConfig(End->Device, Offset, &Value, sizeof(Value), FALSE) || (Value & (LBP_LINK_DISABLE | LBP_LINK_RETRAIN)))
        return FALSE;
    End->Control = Value;
    return TRUE;
}

static BOOLEAN
LbpReadLinkEnd(BUS_LINK_END *End)
{
    PBUS_DEVICE Device = End->Device;
    PCI_EXPRESS_CAPABILITIES_REGISTER Kind;
    USHORT Power, State;

    ASSERT(Device->Lock.OwnerThread == KeGetCurrentThread());
    if (!Device->NativeExpress || Device->PowerLost || Device->Idle.Saved || Device->Quiet || Device->SlotBlocked ||
        Device->PowerState > PowerDeviceD0 || !LbpLinkIdentity(Device) ||
        !LbpFindCapability(Device, PCI_CAPABILITY_ID_PCI_EXPRESS, &End->Express) ||
        End->Express > sizeof(PCI_COMMON_CONFIG) - RTL_SIZEOF_THROUGH_FIELD(PCI_EXPRESS_CAPABILITY, LinkStatus) ||
        !LbpConfig(Device, End->Express + FIELD_OFFSET(PCI_EXPRESS_CAPABILITY, ExpressCapabilities), &Kind, sizeof(Kind), FALSE) ||
        !Kind.CapabilityVersion || Kind.DeviceType != Device->Wake.ExpressType ||
        !LbpReadLinkCaps(End) || !LbpReadLinkStatus(End))
        return FALSE;
    if (LbpFindCapability(Device, PCI_CAPABILITY_ID_POWER_MANAGEMENT, &Power) &&
        (!LbpConfig(Device, Power + FIELD_OFFSET(PCI_PM_CAPABILITY, PMCSR), &State, sizeof(State), FALSE) || (State & 3)))
        return FALSE;
    if (!LbpReadLinkControl(End))
        return FALSE;
    End->Target = Device->RestoreLink ? Device->SavedLink : End->Control;
    return !(End->Target & (LBP_LINK_DISABLE | LBP_LINK_RETRAIN));
}

static BOOLEAN
LbpLinkWrite(BUS_LINK *Link, ULONG Index, USHORT Value)
{
    BUS_LINK_END *End = &Link->End[Index];
    ULONG Offset = End->Express + FIELD_OFFSET(PCI_EXPRESS_CAPABILITY, LinkControl);

    ASSERT(Index < Link->Count);
    ASSERT(End->Device->Lock.OwnerThread == KeGetCurrentThread());
    ASSERT(!(Value & (LBP_LINK_DISABLE | LBP_LINK_RETRAIN)));
    if (End->Control == Value)
        return TRUE;
    return LbpLinkLive(Link) && LbpConfig(End->Device, Offset, &Value, sizeof(Value), TRUE) &&
           LbpReadLinkControl(End) && End->Control == Value;
}

static BOOLEAN
LbpClearAspm(BUS_LINK *Link, BOOLEAN Clock)
{
    for (ULONG I = Link->Count; I > 0; --I)
    {
        USHORT Mask = LBP_LINK_ASPM | (I > 1 && Clock ? LBP_LINK_CLOCK : 0);

        if (!LbpReadLinkControl(&Link->End[I - 1]) || !LbpLinkWrite(Link, I - 1, Link->End[I - 1].Control & ~Mask))
            return FALSE;
    }
    return TRUE;
}

static BOOLEAN
LbpRetrain(BUS_LINK *Link)
{
    BUS_LINK_END *Port = &Link->End[0];
    PCI_EXPRESS_LINK_CONTROL_REGISTER Command;
    ULONG Offset = Port->Express + FIELD_OFFSET(PCI_EXPRESS_CAPABILITY, LinkControl);

    ASSERT(Port->Device->Lock.OwnerThread == KeGetCurrentThread());
    ASSERT(Port->Device->RetrainLink);
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    Command.AsUSHORT = Port->Control;
    Command.RetrainLink = 1;
    if (LbpLinkLive(Link) && LbpConfig(Port->Device, Offset, &Command, sizeof(Command), TRUE))
    {
        for (ULONG I = 0; I <= PCI_READY_MS / PCI_READY_POLL_MS; ++I)
        {
            if (LbpReadLinkStatus(Port))
            {
                if (!LbpLinkLive(Link))
                    break;
                Port->Device->RetrainLink = FALSE;
                for (ULONG J = 0; J < Link->Count; ++J)
                {
                    if (!LbpReadLinkCaps(&Link->End[J]) || !LbpReadLinkStatus(&Link->End[J]))
                        return FALSE;
                }
                return TRUE;
            }
            if (I == PCI_READY_MS / PCI_READY_POLL_MS || !LbpLinkIdentity(Port->Device))
                break;
            LbpWaitForFunction(PCI_READY_POLL_MS);
        }
    }
    DPRINT1("PCI: link retrain failed at %02lx:%lx\n", Port->Device->BusNumber, Port->Device->Address);
    return FALSE;
}

static BOOLEAN
LbpSetCommonClock(BUS_LINK *Link, BOOLEAN Policy)
{
    PBUS_DEVICE Port = Link->End[0].Device;
    USHORT Common = LBP_LINK_COMMON;
    USHORT Previous[RTL_NUMBER_OF(Link->End)];

    for (ULONG I = 0; I < Link->Count; ++I)
    {
        BUS_LINK_END *End = &Link->End[I];

        if (!End->Status.SlotClockConfig || (!Policy && !(End->Target & LBP_LINK_COMMON)))
            Common = 0;
    }
    for (ULONG I = 0; I < Link->Count; ++I)
    {
        BUS_LINK_END *End = &Link->End[I];

        Previous[I] = End->Control & LBP_LINK_COMMON;
        End->Target = (End->Target & ~LBP_LINK_COMMON) | Common;
        if ((End->Control ^ Common) & LBP_LINK_COMMON)
            Port->RetrainLink = TRUE;
    }
    if (!Port->RetrainLink)
        return TRUE;
    if (!LbpClearAspm(Link, FALSE))
        return FALSE;
    for (ULONG I = Link->Count; I > 0; --I)
    {
        USHORT Value = (Link->End[I - 1].Control & ~LBP_LINK_COMMON) | Common;

        if (!LbpLinkWrite(Link, I - 1, Value))
        {
            for (ULONG J = I - 1; J < Link->Count; ++J)
            {
                if (!LbpReadLinkControl(&Link->End[J]) || !LbpLinkWrite(Link, J, (Link->End[J].Control & ~LBP_LINK_COMMON) | Previous[J]))
                    return FALSE;
            }
            if (LbpLinkLive(Link))
                LbpRetrain(Link);
            return FALSE;
        }
    }
    return LbpRetrain(Link);
}

static BOOLEAN
LbpReadSubstates(BUS_LINK_END *End)
{
    PCI_EXPRESS_ENHANCED_CAPABILITY_HEADER Header;
    PCI_EXPRESS_L1_PM_SS_CAPABILITIES_REGISTER Caps;
    ULONG At = sizeof(PCI_COMMON_CONFIG);

    for (ULONG I = 0; I < (PCI_EXTENDED_CONFIG_LENGTH - sizeof(PCI_COMMON_CONFIG)) / sizeof(Header); ++I)
    {
        if (At < sizeof(PCI_COMMON_CONFIG) || (At & 3) || At > PCI_EXTENDED_CONFIG_LENGTH - sizeof(Header) ||
            !LbpConfig(End->Device, At, &Header, sizeof(Header), FALSE) || Header.CapabilityID == MAXUSHORT)
            return FALSE;
        if (Header.CapabilityID == LBP_L1_SS_ID)
        {
            if (Header.Version != 1 || At > PCI_EXTENDED_CONFIG_LENGTH - sizeof(PCI_EXPRESS_L1_PM_SS_CAPABILITY) ||
                !LbpConfig(End->Device, At + FIELD_OFFSET(PCI_EXPRESS_L1_PM_SS_CAPABILITY, L1PmSsCapabilities), &Caps, sizeof(Caps), FALSE) ||
                Caps.AsULONG == MAXULONG)
                return FALSE;
            End->Substates = (USHORT)(At + FIELD_OFFSET(PCI_EXPRESS_L1_PM_SS_CAPABILITY, L1PmSsControl1));
            End->L11 = Caps.L1PmSsSupported && Caps.AspmL11Supported;
            return LbpConfig(End->Device, End->Substates, &End->SubControl, sizeof(ULONG), FALSE) && End->SubControl != MAXULONG;
        }
        if (!Header.Next)
            return TRUE;
        if (Header.Next == At)
            return FALSE;
        At = Header.Next;
    }
    return FALSE;
}

static BOOLEAN
LbpWriteSubstates(BUS_LINK *Link, ULONG Index, ULONG Bits)
{
    BUS_LINK_END *End = &Link->End[Index];
    ULONG Value, Read;

    ASSERT(!(Link->End[0].Control & L1EntrySupport));
    ASSERT(!(Link->End[1].Control & L1EntrySupport));
    ASSERT(!Bits || (Bits == LBP_ASPM_L11 && End->L11));
    if (!End->Substates)
        return !Bits;
    ASSERT(End->Substates >= sizeof(PCI_COMMON_CONFIG));
    if (!LbpConfig(End->Device, End->Substates, &Read, sizeof(Read), FALSE) || Read == MAXULONG)
        return FALSE;
    Value = (Read & ~(LBP_ASPM_L11 | LBP_ASPM_L12)) | Bits;
    return Read == Value || (LbpLinkLive(Link) && LbpConfig(End->Device, End->Substates, &Value, sizeof(Value), TRUE) &&
                             LbpConfig(End->Device, End->Substates, &Read, sizeof(Read), FALSE) && Read == Value);
}

static BOOLEAN
LbpSetSubstates(BUS_LINK *Link, BOOLEAN Enable)
{
    BUS_LINK_END *Port = &Link->End[0], *Device = &Link->End[1];
    ULONG Bits = Enable && Port->L11 && Device->L11 ? LBP_ASPM_L11 : 0;
    ULONG Mask = LBP_ASPM_L11 | LBP_ASPM_L12;

    if ((Port->SubControl & Mask) == Bits && (Device->SubControl & Mask) == Bits)
        return TRUE;
    if (!LbpClearAspm(Link, FALSE) || !LbpWriteSubstates(Link, 1, 0) || !LbpWriteSubstates(Link, 0, 0))
        return FALSE;
    if (!Bits)
        return TRUE;
    if (!LbpWriteSubstates(Link, 0, Bits))
        return FALSE;
    if (LbpWriteSubstates(Link, 1, Bits))
        return TRUE;
    if (LbpLinkLive(Link) && LbpWriteSubstates(Link, 1, 0))
        LbpWriteSubstates(Link, 0, 0);
    return FALSE;
}

static BOOLEAN
LbpSetLinkControls(BUS_LINK *Link, BOOLEAN EnableL1)
{
    for (ULONG I = 0; I < Link->Count; ++I)
    {
        ULONG Index = EnableL1 ? I : Link->Count - 1 - I;

        if (!LbpLinkWrite(Link, Index, Link->End[Index].Target))
            return FALSE;
    }
    return TRUE;
}

static BOOLEAN
LbpProgramLink(BUS_LINK *Link, BUS_LINK_LIMIT *Limit, ULONG Policy)
{
    BOOLEAN Clock = Policy != 0, Explicit = Policy <= 2;
    ULONG Aspm = Policy == 2 ? LBP_LINK_ASPM : Policy == 1 ? L0sEntrySupport : 0;
    ULONG Functions = LBP_LINK_ASPM;
    BOOLEAN Substates;

    ASSERT(Link->Count >= 2 && Link->Count <= RTL_NUMBER_OF(Link->End));
    ASSERT(LbpLinkAllowed);
    if (!Explicit && !Link->Restore && !Link->Inserted)
        return TRUE;
    if ((Aspm || Link->Restore) && !LbpSetCommonClock(Link, Aspm != 0))
        return FALSE;
    if (!Explicit)
        Aspm = LBP_LINK_ASPM;
    for (ULONG I = 0; I < Link->Count; ++I)
    {
        BUS_LINK_END *End = &Link->End[I];
        ULONG Exit = End->Caps.L1ExitLatency;

        if (I && (!End->Caps.ClockPowerManagement || (!Explicit && !Link->Inserted && !(End->Target & LBP_LINK_CLOCK))))
            Clock = FALSE;
        if (I)
            Functions &= End->Target;
        Aspm &= End->Caps.ActiveStatePMSupport;
        if (End->Caps.L0sExitLatency > Limit->L0s)
            Aspm &= ~L0sEntrySupport;
        if (Limit->L1Us != MAXULONG && (Exit == 7 || (1u << Exit) > Limit->L1Us))
            Aspm &= ~L1EntrySupport;
    }
    if (Limit->Blocked || !Limit->Endpoint)
        Aspm = 0;
    if (!Explicit && !(Link->End[0].Target & Functions & L1EntrySupport))
        Aspm &= ~L1EntrySupport;
    if (Explicit)
    {
        Substates = LbpReadSubstates(&Link->End[0]) && LbpReadSubstates(&Link->End[1]);
        if (!Substates)
            Aspm &= ~L1EntrySupport;
        else if (!LbpSetSubstates(Link, !!(Aspm & L1EntrySupport)))
            return FALSE;
    }
    for (ULONG I = 0; I < Link->Count; ++I)
    {
        BUS_LINK_END *End = &Link->End[I];

        if (Explicit)
            End->Target = (End->Target & ~LBP_LINK_ASPM) | Aspm;
        else if (Link->Restore)
            End->Target &= ~LBP_LINK_ASPM | (Aspm & (I ? Functions : End->Target));
        if (I)
            End->Target = (End->Target & ~LBP_LINK_CLOCK) | (Clock ? LBP_LINK_CLOCK : 0);
    }
    if (!LbpSetLinkControls(Link, !!(Aspm & L1EntrySupport)))
    {
        if (LbpLinkLive(Link) && !LbpClearAspm(Link, TRUE))
            DPRINT1("PCI: cannot disable link power at %02lx:%lx\n", Link->End[0].Device->BusNumber, Link->End[0].Device->Address);
        return FALSE;
    }
    for (ULONG I = 0; I < Link->Count; ++I)
        Link->End[I].Device->RestoreLink = FALSE;
    return TRUE;
}

static VOID
LbpLimitLink(BUS_LINK_LIMIT *Limit, UCHAR L0s, ULONG L1Us)
{
    if (!Limit->Endpoint || L0s < Limit->L0s)
        Limit->L0s = L0s;
    if (!Limit->Endpoint || L1Us < Limit->L1Us)
        Limit->L1Us = L1Us;
    Limit->Endpoint = TRUE;
}

static BOOLEAN
LbpReadFunctions(PBUS_DEVICE Bus, BUS_LINK *Link)
{
    PBUS_DEVICE First = Link->End[1].Device;
    PCI_SLOT_NUMBER Slot = {0};
    ULONG Seen = 0;

    ASSERT(Bus->Lock.OwnerThread == KeGetCurrentThread());
    if (First->SlotNumber.u.AsULONG)
        return FALSE;
    for (ULONG I = 0; I < Link->Count; ++I)
    {
        BUS_LINK_END *End = &Link->End[I];
        PBUS_DEVICE Device = End->Device;
        PCI_EXPRESS_DEVICE_CAPABILITIES_REGISTER Caps;
        ULONG Bit = 1u << Device->SlotNumber.u.bits.FunctionNumber;

        if (!LbpReadLinkEnd(End))
            return FALSE;
        if (Device->RestoreLink)
            Link->Restore = TRUE;
        if (!I)
            continue;
        if (Device->SlotNumber.u.bits.DeviceNumber || (Seen & Bit))
            return FALSE;
        Seen |= Bit;
        if (Device->Wake.ExpressType == PciExpressUpstreamSwitchPort && Link->Count == 2)
            continue;
        if (Device->Wake.ExpressType != PciExpressEndpoint && Device->Wake.ExpressType != PciExpressLegacyEndpoint)
            return FALSE;
        if (!LbpConfig(Device, End->Express + FIELD_OFFSET(PCI_EXPRESS_CAPABILITY, DeviceCapabilities), &Caps, sizeof(Caps), FALSE) ||
            Caps.AsULONG == MAXULONG)
            return FALSE;
        LbpLimitLink(&Bus->LinkLimit, Caps.L0sAcceptableLatency, Caps.L1AcceptableLatency == 7 ? MAXULONG : 1u << Caps.L1AcceptableLatency);
    }
    if (!PCI_MULTIFUNCTION_DEVICE(&First->PciConfig))
        return Link->Count == 2;
    for (ULONG I = 1; I < PCI_MAX_FUNCTION; ++I)
    {
        USHORT Id = PCI_INVALID_VENDORID;

        if (Seen & (1u << I))
            continue;
        Slot.u.bits.FunctionNumber = I;
        if (PciHalReadConfig(Bus->Segment, Bus->BusNumber, Slot.u.AsULONG, &Id, 0, sizeof(Id)) != sizeof(Id) ||
            (Id && Id != PCI_INVALID_VENDORID))
            return FALSE;
    }
    return TRUE;
}

static VOID
LbpApplyLink(PBUS_DEVICE Bus, ULONG Policy)
{
    PBUS_DEVICE Port = Bus->Bridge;
    BUS_LINK Link = {0};
    PLIST_ENTRY Entry;
    ULONG Held = 1;

    ASSERT(LbpPciBusLock.OwnerThread == KeGetCurrentThread());
    ASSERT(Bus->Lock.OwnerThread == KeGetCurrentThread());
    ASSERT(Port->Parent->Lock.OwnerThread == KeGetCurrentThread());
    ASSERT(LbpLinkPort(Port));
    ASSERT(Port->Lock.OwnerThread == KeGetCurrentThread());
    ASSERT(Bus->LinkLimit.Online);
    Link.Inserted = Bus->HotPlugged && ReadAcquire(&Port->NativeSlot);
    Link.End[Link.Count++].Device = Port;
    for (Entry = Bus->Children.Flink; Entry != &Bus->Children; Entry = Entry->Flink)
    {
        PBUS_DEVICE Child = CONTAINING_RECORD(Entry, BUS_DEVICE, Link);

        ASSERT(Child->Parent == Bus);
        if (Child->Absent || Child->Missing)
            continue;
        if (Link.Count == RTL_NUMBER_OF(Link.End))
        {
            Bus->LinkLimit.Blocked = TRUE;
            return;
        }
        ULONG At = Link.Count++;

        while (At > 1 && Link.End[At - 1].Device->SlotNumber.u.bits.FunctionNumber > Child->SlotNumber.u.bits.FunctionNumber)
        {
            Link.End[At].Device = Link.End[At - 1].Device;
            --At;
        }
        Link.End[At].Device = Child;
    }
    if (Link.Count == 1)
        return;
    while (Held < Link.Count)
    {
        PBUS_DEVICE Device = Link.End[Held].Device;

        if (!NT_SUCCESS(IoAcquireRemoveLock(&Device->RemoveLock, &Link)))
            break;
        KeWaitForSingleObject(&Device->Lock, Executive, KernelMode, FALSE, NULL);
        ++Held;
    }
    if (Held != Link.Count || !Port->Started || !LbpReadFunctions(Bus, &Link))
        Bus->LinkLimit.Blocked = TRUE;
    else if (!LbpProgramLink(&Link, &Bus->LinkLimit, Policy))
    {
        Bus->LinkLimit.Blocked = TRUE;
        DPRINT1("PCI: cannot set link power at %02lx:%lx\n", Port->BusNumber, Port->Address);
    }
    while (Held > 1)
    {
        PBUS_DEVICE Device = Link.End[--Held].Device;

        ASSERT(Device->Lock.OwnerThread == KeGetCurrentThread());
        KeReleaseMutex(&Device->Lock, FALSE);
        IoReleaseRemoveLock(&Device->RemoveLock, &Link);
    }
}

static PBUS_DEVICE
LbpLinkRoot(PBUS_DEVICE Port)
{
    while (Port && Port->Wake.ExpressType != PciExpressRootPort)
        Port = Port->Bridge;
    return Port;
}

static VOID
LbpUpdateTree(PBUS_DEVICE RootPort, ULONG Policy)
{
    PBUS_DEVICE Parent = RootPort->Parent;
    PLIST_ENTRY Entry;

    ASSERT(LbpPciBusLock.OwnerThread == KeGetCurrentThread());
    ASSERT(RootPort->Wake.ExpressType == PciExpressRootPort);
    KeWaitForSingleObject(&Parent->Lock, Executive, KernelMode, FALSE, NULL);
    for (Entry = LbpPciBuses.Flink; Entry != &LbpPciBuses; Entry = Entry->Flink)
    {
        PBUS_DEVICE Bus = CONTAINING_RECORD(Entry, BUS_DEVICE, Link);

        if (LbpLinkRoot(Bus->Bridge) != RootPort)
            continue;
        KeWaitForSingleObject(&Bus->Lock, Executive, KernelMode, FALSE, NULL);
        RtlZeroMemory(&Bus->LinkLimit, sizeof(Bus->LinkLimit));
    }
    for (Entry = LbpPciBuses.Flink; Entry != &LbpPciBuses; Entry = Entry->Flink)
    {
        PBUS_DEVICE Bus = CONTAINING_RECORD(Entry, BUS_DEVICE, Link);
        PBUS_DEVICE Port = Bus->Bridge;
        BUS_LINK_END End = {0};

        if (LbpLinkRoot(Port) != RootPort)
            continue;
        ASSERT(Bus->Lock.OwnerThread == KeGetCurrentThread());
        if ((Port != RootPort && !Port->Parent->LinkLimit.Online) ||
            Bus->Missing || !Bus->Started || Bus->QuietOwner || !Bus->NativeExpress ||
            Port->Absent || Port->Missing || !NT_SUCCESS(IoAcquireRemoveLock(&Port->RemoveLock, Bus)))
            continue;
        KeWaitForSingleObject(&Port->Lock, Executive, KernelMode, FALSE, NULL);
        Bus->LinkLimit.Held = TRUE;
        End.Device = Port;
        Bus->LinkLimit.Online = Port->Started && LbpReadLinkEnd(&End);
    }
    for (Entry = LbpPciBuses.Blink; Entry != &LbpPciBuses; Entry = Entry->Blink)
    {
        PBUS_DEVICE Bus = CONTAINING_RECORD(Entry, BUS_DEVICE, Link);
        PBUS_DEVICE Above = Bus->Bridge;

        if (LbpLinkRoot(Above) != RootPort)
            continue;
        ASSERT(Bus->Lock.OwnerThread == KeGetCurrentThread());
        if (!Bus->LinkLimit.Online)
            Bus->LinkLimit.Blocked = !IsListEmpty(&Bus->Children);
        else if (LbpLinkPort(Above))
            LbpApplyLink(Bus, Policy);
        if (Above != RootPort && Above->Parent->LinkLimit.Online)
        {
            BUS_LINK_LIMIT *Limit = &Above->Parent->LinkLimit;
            ULONG Us = Bus->LinkLimit.L1Us;

            ASSERT(Above->Parent->Lock.OwnerThread == KeGetCurrentThread());
            if (Bus->LinkLimit.Blocked || Bus->Missing || Above->Missing || Above->Absent)
                Limit->Blocked = TRUE;
            if (Above->Wake.ExpressType == PciExpressUpstreamSwitchPort && Us && Us != MAXULONG)
                --Us;
            if (Bus->LinkLimit.Endpoint)
                LbpLimitLink(Limit, Bus->LinkLimit.L0s, Us);
        }
        if (Bus->LinkLimit.Held)
        {
            ASSERT(Above->Lock.OwnerThread == KeGetCurrentThread());
            Bus->LinkLimit.Held = FALSE;
            KeReleaseMutex(&Above->Lock, FALSE);
            IoReleaseRemoveLock(&Above->RemoveLock, Bus);
        }
        Bus->LinkLimit.Online = FALSE;
    }
    for (Entry = LbpPciBuses.Blink; Entry != &LbpPciBuses; Entry = Entry->Blink)
    {
        PBUS_DEVICE Bus = CONTAINING_RECORD(Entry, BUS_DEVICE, Link);

        if (LbpLinkRoot(Bus->Bridge) == RootPort)
            KeReleaseMutex(&Bus->Lock, FALSE);
    }
    KeReleaseMutex(&Parent->Lock, FALSE);
}

VOID
LbpUpdateLinkPower(PBUS_DEVICE Device)
{
    PBUS_DEVICE RootPort = NULL;
    PLIST_ENTRY Entry;
    ULONG Policy;

    PAGED_CODE();
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    if (!LbpLinkAllowed)
        return;
    if (Device)
    {
        ASSERT(Device->Lock.OwnerThread != KeGetCurrentThread());
        ASSERT(Device->Pci);
        if (!Device->NativeExpress || !NT_SUCCESS(IoAcquireRemoveLock(&Device->RemoveLock, &Policy)))
            return;
        RootPort = LbpLinkRoot(Device->Fdo ? Device->Bridge : Device);
        if (!RootPort)
        {
            IoReleaseRemoveLock(&Device->RemoveLock, &Policy);
            return;
        }
    }
    KeWaitForSingleObject(&LbpPciBusLock, Executive, KernelMode, FALSE, NULL);
    if (!PopReadPowerSetting(&GUID_PCIEXPRESS_ASPM_POLICY, &Policy, sizeof(Policy)) || Policy > 2)
        Policy = MAXULONG;
    for (Entry = LbpPciBuses.Flink; Entry != &LbpPciBuses; Entry = Entry->Flink)
    {
        PBUS_DEVICE Bus = CONTAINING_RECORD(Entry, BUS_DEVICE, Link);

        if (Bus->NativeExpress && Bus->Bridge && Bus->Bridge->Wake.ExpressType == PciExpressRootPort &&
            (!RootPort || RootPort == Bus->Bridge))
            LbpUpdateTree(Bus->Bridge, Policy);
    }
    KeReleaseMutex(&LbpPciBusLock, FALSE);
    if (Device)
        IoReleaseRemoveLock(&Device->RemoveLock, &Policy);
}

static NTSTATUS NTAPI
LbpLinkSetting(LPCGUID Setting, PVOID Value, ULONG Length, PVOID Context)
{
    ULONG Index;

    UNREFERENCED_PARAMETER(Context);
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(IsEqualGUID(Setting, &GUID_PCIEXPRESS_ASPM_POLICY));
    if (Value && Length == sizeof(Index))
    {
        RtlCopyMemory(&Index, Value, sizeof(Index));
        if (Index <= 2)
            LbpUpdateLinkPower(NULL);
    }
    return STATUS_SUCCESS;
}

static VOID
LbpWatchLinkPower(VOID)
{
    PFADT Fixed = HalGetCachedAcpiTable ? HalGetCachedAcpiTable(FADT_SIGNATURE, NULL, NULL) : NULL;
    NTSTATUS Status;

    C_ASSERT(FIELD_OFFSET(FADT, boot_arch) == 109);
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    LbpLinkAllowed = Fixed && Fixed->Header.Revision >= 3 && Fixed->Header.Length >= RTL_SIZEOF_THROUGH_FIELD(FADT, boot_arch) &&
                     !(Fixed->boot_arch & LBP_FADT_NO_ASPM);
    if (!LbpLinkAllowed)
        return;
    Status = PoRegisterPowerSettingCallback(NULL, &GUID_PCIEXPRESS_ASPM_POLICY, LbpLinkSetting, NULL, &LbpLinkWatch);
    if (!NT_SUCCESS(Status))
        DPRINT1("PCI: cannot watch link power policy, 0x%08lx\n", Status);
}
