/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Drive PCI Express slots through the port interrupt in t_pme.c
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define SLOT_REG(Member) (EXPRESS + FIELD_OFFSET(PCI_EXPRESS_CAPABILITY, Member))
#define SLOT_CONTROL (*Word(&Port, SLOT_REG(SlotControl)))
#define SLOT_STATUS (*Word(&Port, SLOT_REG(SlotStatus)))
#define LINK_STATUS (*Word(&Port, SLOT_REG(LinkStatus)))

static BUS_DEVICE Down;
static ULONG Changes, Ejects, Commands, Waited, SlotAcks;
static ULONG EjectMask;
static BOOLEAN PullSibling;
static USHORT Again, PowerOffControl;
static ULONG PowerOffTime, IndicatorOffTime;
static BOOLEAN SuppressCompletion, LateLink, PullDuringSettle, FailAck, ColdCard, Unwired;
static BOOLEAN NoLinkReport, CompleteDuringWait, LateEnable;
static PKTIMER ButtonTimer;

static BOOLEAN
WriteSlot(ULONG Offset, USHORT Value)
{
    if (Offset == SLOT_REG(SlotStatus))
    {
        HOST_CHECK(KeGetCurrentIrql() == HIGH_LEVEL);
        HOST_CHECK(Value && !(Value & ~0x11b) && !(Value & ~SLOT_STATUS));
        if (FailAck)
        {
            FailAck = FALSE;
            return TRUE;
        }
        ++SlotAcks;
        SLOT_STATUS &= ~Value;
        SLOT_STATUS |= Again;
        Again = 0;
        return TRUE;
    }
    if (Offset != SLOT_REG(SlotControl))
        return FALSE;
    HOST_CHECK(!(SLOT_STATUS & 0x10));
    HOST_CHECK((SLOT_CONTROL & 0x2000) == (Value & 0x2000));
    if (!(SLOT_CONTROL & 0x400) && (Value & 0x400))
    {
        PowerOffControl = Value;
        PowerOffTime = Waited;
    }
    if ((SLOT_CONTROL & 0x300) != 0x300 && (Value & 0x300) == 0x300)
        IndicatorOffTime = Waited;
    ++Commands;
    SLOT_CONTROL = Value;
    if (!SuppressCompletion)
        SLOT_STATUS |= 0x10;
    return TRUE;
}

NTSTATUS NTAPI
KeDelayExecutionThread(KPROCESSOR_MODE Mode, BOOLEAN Alertable, PLARGE_INTEGER Delay)
{
    HOST_CHECK(KeGetCurrentIrql() == PASSIVE_LEVEL && Delay->QuadPart < 0);
    if (CompleteDuringWait)
    {
        HOST_CHECK(Delay->QuadPart == -100000);
        CompleteDuringWait = SuppressCompletion = FALSE;
        SLOT_STATUS |= 0x10;
        HOST_CHECK(Interrupt(0, 0));
        HOST_CHECK(!(SLOT_STATUS & 0x10));
    }
    if (PullDuringSettle && Delay->QuadPart == -1000000)
    {
        PullDuringSettle = FALSE;
        SLOT_STATUS = 8;
        LINK_STATUS = 0;
        HOST_CHECK(Interrupt(0, 0));
    }
    if (LateLink)
    {
        LateLink = FALSE;
        LINK_STATUS = 0x2000;
    }
    Waited += (ULONG)(-Delay->QuadPart / 10000);
    return STATUS_SUCCESS;
}

BOOLEAN NTAPI
KeSetTimer(PKTIMER Timer, LARGE_INTEGER Due, PKDPC Dpc)
{
    HOST_CHECK(Due.QuadPart == -50000000 && Dpc);
    ButtonTimer = Timer;
    return KeSetTimerEx(Timer, Due, 0, Dpc);
}

VOID NTAPI
IoInvalidateDeviceRelations(PDEVICE_OBJECT Object, DEVICE_RELATION_TYPE Type)
{
    HOST_CHECK(KeGetCurrentIrql() == PASSIVE_LEVEL && Object == Port.Device.Self && Type == BusRelations);
    ++Changes;
}

VOID NTAPI
IoRequestDeviceEject(PDEVICE_OBJECT Object)
{
    PBUS_DEVICE Child = Object->DeviceExtension;
    ULONG Mask = 1u << Child->SlotNumber.u.bits.FunctionNumber;

    HOST_CHECK(KeGetCurrentIrql() == PASSIVE_LEVEL);
    HOST_CHECK(!Down.Lock.OwnerThread && !Port.Device.Lock.OwnerThread);
    HOST_CHECK(Object == First.Device.Self || Object == Second.Device.Self);
    HOST_CHECK(!(EjectMask & Mask));
    EjectMask |= Mask;
    ++Ejects;
    if (PullSibling)
    {
        HOST_CHECK(Object == First.Device.Self);
        KeWaitForSingleObject(&Down.Lock, Executive, KernelMode, FALSE, NULL);
        Second.Device.Absent = TRUE;
        KeReleaseMutex(&Down.Lock, FALSE);
        PullSibling = FALSE;
    }
}

PBUS_DEVICE
LbpReferenceSlotBus(PBUS_DEVICE Device)
{
    HOST_CHECK(Device == &Port.Device);
    return NT_SUCCESS(IoAcquireRemoveLock(&Down.RemoveLock, Device)) ? &Down : NULL;
}

static VOID
MakeSlot(ULONG Type, ULONG Caps, ULONG Messages, BOOLEAN Extended)
{
    Init(&Port, 0, 4, NULL, Type);
    Init(&First, 1, 0, &Port, PciExpressEndpoint);
    memset(&Down, 0, sizeof(Down));
    KeInitializeMutex(&Down.Lock, 0);
    IoInitializeRemoveLock(&Down.RemoveLock, BUS_TAG, 0, 0);
    InitializeListHead(&Down.Children);
    Down.Fdo = Down.Pci = Down.Started = TRUE;
    Down.Bridge = &Port.Device;
    Down.Physical = Port.Device.Self;
    Down.BusNumber = 1;
    First.Device.Parent = &Down;
    First.Device.Reported = TRUE;
    Port.Device.PciConfig.HeaderType = PCI_BRIDGE_TYPE;
    memset(&Port.Device.Messages, 0, sizeof(Port.Device.Messages));
    *Word(&Port, EXPRESS + 2) |= 0x100;
    *(PULONG)(Port.Config + SLOT_REG(SlotCapabilities)) = Caps;
    *(PULONG)(Port.Config + SLOT_REG(LinkCapabilities)) = NoLinkReport ? 0 : 1u << 20;
    SLOT_CONTROL = 0x27c0;
    if (ColdCard)
    {
        SLOT_STATUS = Unwired ? 0 : 0x40;
        LINK_STATUS = 0x2000;
    }
    Changes = Ejects = EjectMask = Commands = Waited = SlotAcks = 0;
    PowerOffControl = PowerOffTime = IndicatorOffTime = 0;
    ButtonTimer = NULL;
    SuppressCompletion = LateEnable || (Caps & (1u << 18));
    LbpFindMessages(&Port.Device);
    Start(Messages, Extended);
    Drain();
    HostRunWorkItems();
}

static VOID
ServeSlot(USHORT Status)
{
    SLOT_STATUS |= Status;
    HOST_CHECK(Interrupt(0, 0));
    Drain();
    HostRunWorkItems();
}

static VOID
TestSlotPower(VOID)
{
    MakeSlot(PciExpressRootPort, 0x4007b, 0, FALSE);
    HOST_CHECK(!(SLOT_CONTROL & 0x10) && !Waited);
    LateLink = TRUE;
    ServeSlot(0x48);
    HOST_CHECK(Changes == 1 && Waited == 110 && !LateLink);
    InsertTailList(&Down.Children, &First.Device.Link);
    LbpArmSleep(PowerSystemSleeping3);
    HOST_CHECK(!(SLOT_CONTROL & 0x20));
    SLOT_STATUS = 0x48;
    HOST_CHECK(!Interrupt(0, 0));
    LbpDisarmSleep();
    Drain();
    HostRunWorkItems();
    HOST_CHECK(First.Device.Absent && Changes == 2 && (SLOT_CONTROL & 0x20));
    HOST_CHECK(LbpSetFunctionPower(&Port.Device, PowerDeviceD3, PowerActionNone) == STATUS_SUCCESS);
    HOST_CHECK(!(SLOT_CONTROL & 0x20));
    SLOT_STATUS = LINK_STATUS = 0;
    HOST_CHECK(!Interrupt(0, 0));
    HOST_CHECK(LbpSetFunctionPower(&Port.Device, PowerDeviceD0, PowerActionNone) == STATUS_SUCCESS);
    Drain();
    HostRunWorkItems();
    HOST_CHECK(Changes == 3 && (SLOT_CONTROL & 0x20));
    HOST_CHECK(LbpSetFunctionPower(&Port.Device, PowerDeviceD3, PowerActionSleep) == STATUS_SUCCESS);
    HOST_CHECK(!(SLOT_CONTROL & 0x20));
    LbpArmSleep(PowerSystemSleeping3);
    LbpDisarmSleep();
    HOST_CHECK(!(SLOT_CONTROL & 0x20));
    HOST_CHECK(LbpSetFunctionPower(&Port.Device, PowerDeviceD0, PowerActionSleep) == STATUS_SUCCESS);
    HOST_CHECK(SLOT_CONTROL & 0x20);
    Stop();
}

static VOID
TestButton(VOID)
{
    MakeSlot(PciExpressRootPort, 0x7b, 0, FALSE);
    LINK_STATUS = 0x2000;
    ServeSlot(0x49);
    HOST_CHECK(ButtonTimer && HostTimerSet(ButtonTimer) && !Changes && (SLOT_CONTROL & 0x700) == 0x600);
    ServeSlot(1);
    HOST_CHECK(ButtonTimer && !HostTimerSet(ButtonTimer) && !Changes && (SLOT_CONTROL & 0x700) == 0x700);
    ServeSlot(0x100);
    HOST_CHECK(Port.Device.SlotBlocked && !Changes);
    ServeSlot(1);
    if (ButtonTimer && HostTimerSet(ButtonTimer))
    {
        HostExpireTimer(ButtonTimer);
        Drain();
        HostRunWorkItems();
    }
    HOST_CHECK(!Ejects && Changes == 1 && (SLOT_CONTROL & 0x700) == 0x100);
    InsertTailList(&Down.Children, &First.Device.Link);
    LbpReadSlot(&First.Device);
    HOST_CHECK(First.Device.Removable && First.Device.Ejectable);
    ServeSlot(1);
    HOST_CHECK(ButtonTimer && HostTimerSet(ButtonTimer) && !Ejects);
    ServeSlot(1);
    HOST_CHECK(ButtonTimer && !HostTimerSet(ButtonTimer) && !Ejects);
    ServeSlot(1);
    if (ButtonTimer && HostTimerSet(ButtonTimer))
    {
        HostExpireTimer(ButtonTimer);
        Drain();
        HOST_CHECK(!Ejects);
        HostRunWorkItems();
    }
    HOST_CHECK(Ejects == 1 && !First.Device.Absent);
    if (First.Device.Ejectable)
        HOST_CHECK(LbpEject(&First.Device) == STATUS_SUCCESS);
    HOST_CHECK((SLOT_CONTROL & 0x720) == 0x720 && First.Device.Absent);
    SLOT_STATUS = 0;
    ServeSlot(8);
    ServeSlot(0x48);
    HOST_CHECK(!(SLOT_CONTROL & 0x400));
    ServeSlot(0x103);
    HOST_CHECK((SLOT_CONTROL & 0x400) && Ejects == 1);
    Stop();
}

static VOID
TestCard(BOOLEAN Direct, BOOLEAN Reverse, BOOLEAN Pull)
{
    PBUS_DEVICE A = Reverse ? &Second.Device : &First.Device;
    PBUS_DEVICE B = Reverse ? &First.Device : &Second.Device;
    ULONG Before;
    LONG References;

    ColdCard = TRUE;
    MakeSlot(PciExpressRootPort, 0x7b, 4, TRUE);
    ColdCard = FALSE;
    Init(&Second, 1, 0, &Port, PciExpressEndpoint);
    Init(&Other, 1, 0, &Port, PciExpressEndpoint);
    Init(&Bridge, 1, 0, &Port, PciExpressEndpoint);
    Second.Device.SlotNumber.u.bits.FunctionNumber = 3;
    Other.Device.SlotNumber.u.bits.FunctionNumber = 1;
    Bridge.Device.SlotNumber.u.bits.FunctionNumber = 7;
    Second.Device.Parent = Other.Device.Parent = Bridge.Device.Parent = &Down;
    Second.Device.Reported = Other.Device.Reported = Bridge.Device.Reported = TRUE;
    Other.Device.Missing = Bridge.Device.Absent = TRUE;
    InsertTailList(&Down.Children, &Other.Device.Link);
    InsertTailList(&Down.Children, &First.Device.Link);
    InsertTailList(&Down.Children, &Bridge.Device.Link);
    InsertTailList(&Down.Children, &Second.Device.Link);
    LbpReadSlot(&First.Device);
    LbpReadSlot(&Second.Device);
    LbpReadSlot(&Other.Device);
    LbpReadSlot(&Bridge.Device);
    HOST_CHECK(A->Ejectable && B->Ejectable);
    B->Started = !Reverse;
    PullSibling = Pull;
    Before = Changes;
    References = HostObjectReferences;
    if (!Direct)
    {
        ServeSlot(1);
        HOST_CHECK(ButtonTimer && HostTimerSet(ButtonTimer) && !Ejects);
        if (ButtonTimer && HostTimerSet(ButtonTimer))
        {
            HostExpireTimer(ButtonTimer);
            Drain();
            HOST_CHECK(!Ejects);
            HostRunWorkItems();
        }
        if (Pull)
        {
            HOST_CHECK(!PullSibling && Ejects == 1 && EjectMask == 1);
            HOST_CHECK(B->Absent && !A->Absent);
            HOST_CHECK(LbpEject(A) == STATUS_SUCCESS);
            HOST_CHECK(A->Absent && (SLOT_CONTROL & 0x400));
            HOST_CHECK(HostObjectReferences == References);
            Stop();
            return;
        }
        HOST_CHECK(Ejects == 2 && EjectMask == 9);
        HOST_CHECK(HostObjectReferences == References);
    }
    HOST_CHECK(!(SLOT_CONTROL & 0x400) && !A->Absent && !B->Absent);
    HOST_CHECK(LbpEject(A) == STATUS_SUCCESS);
    HOST_CHECK(Changes == Before && !Port.Device.SlotBlocked);
    HOST_CHECK(!(SLOT_CONTROL & 0x400) && !A->Absent && !B->Absent);
    if (Direct)
        HOST_CHECK(Ejects == 1 && EjectMask == (1u << B->SlotNumber.u.bits.FunctionNumber));
    B->Started = FALSE;
    if (Direct)
        A->Started = TRUE;
    HOST_CHECK(LbpEject(B) == STATUS_SUCCESS);
    if (Direct)
    {
        HOST_CHECK(Ejects == 2 && EjectMask == 9);
        HOST_CHECK(Changes == Before && !(SLOT_CONTROL & 0x400));
        A->Started = FALSE;
        HOST_CHECK(LbpEject(A) == STATUS_SUCCESS);
    }
    HOST_CHECK((SLOT_CONTROL & 0x400) && A->Absent && B->Absent);
    HOST_CHECK(Changes == Before + 1 && Port.Device.SlotBlocked);
    HOST_CHECK(HostObjectReferences == References);
    HOST_CHECK(Down.RemoveLock.Common.IoCount == 1);
    Stop();
}

static VOID
TestSlotStop(VOID)
{
    for (ULONG I = 0; I < 3; ++I)
    {
        MakeSlot(PciExpressRootPort, 0x7b, 0, FALSE);
        if (I == 2)
        {
            ServeSlot(1);
            HOST_CHECK(ButtonTimer && HostTimerSet(ButtonTimer));
        }
        SLOT_STATUS = 0x48;
        HOST_CHECK(Interrupt(0, 0));
        if (I == 1)
            Drain();
        Stop();
        HOST_CHECK(!Changes && !Ejects && !(SLOT_CONTROL & 0x20));
    }
    MakeSlot(PciExpressRootPort, 0x7b, 0, FALSE);
    SuppressCompletion = TRUE;
    LINK_STATUS = 0x2000;
    ServeSlot(0x48);
    HOST_CHECK(Waited == 1000 && !Changes);
    ULONG Before = Commands;
    ServeSlot(8);
    HOST_CHECK(Commands == Before);
    ServeSlot(0x10);
    Stop();
    LateEnable = TRUE;
    MakeSlot(PciExpressRootPort, 0x7b, 0, FALSE);
    LateEnable = SuppressCompletion = FALSE;
    HOST_CHECK(Waited == 1000 && Commands == 1 && (SLOT_CONTROL & 0x20));
    LINK_STATUS = 0x2000;
    ServeSlot(0x58);
    HOST_CHECK(Changes == 1 && Commands == 2 && SLOT_STATUS == 0x40);
    Stop();
    HOST_CHECK(!(SLOT_CONTROL & 0x20));
    MakeSlot(PciExpressRootPort, 0x3b, 0, FALSE);
    HOST_CHECK(!Commands && !Interrupt(0, 0));
    Stop();
}

static VOID
TestColdLink(BOOLEAN Pull)
{
    PBUS_DEVICE Child = &First.Device;
    AML_NODE *Resource = Firmware("\\_SB.PWRD");
    ULONG Before;

    MakeSlot(PciExpressRootPort, 0x7b, 0, FALSE);
    LINK_STATUS = 0x2000;
    ServeSlot(0x48);
    InsertTailList(&Down.Children, &Child->Link);
    Child->Node = Firmware("\\_SB.POWR");
    Child->PowerState = PowerDeviceUnspecified;
    HOST_CHECK(LbpSetFunctionPower(Child, PowerDeviceD0, PowerActionNone) == STATUS_SUCCESS);
    HOST_CHECK(Resource->PowerUsers == 1);
    LbpEnableCold(Child, TRUE);
    HOST_CHECK(LbpSetFunctionPower(Child, PowerDeviceD3, PowerActionNone) == STATUS_SUCCESS);
    HOST_CHECK(!Resource->PowerUsers && Child->PowerLost && Child->Idle.LastTransition == LastDStateTransitionD3cold);
    HOST_CHECK(Port.Device.PowerState == PowerDeviceD0 && Port.Device.Pme->Active);
    Before = Commands;
    LINK_STATUS = 0;
    ServeSlot(0x100);
    HOST_CHECK(!Child->Absent && !Port.Device.SlotBlocked && Changes == 1);
    HOST_CHECK(Commands == Before && !(SLOT_CONTROL & 0x400));
    if (Pull)
    {
        SLOT_STATUS = 0;
        ServeSlot(0x108);
        HOST_CHECK(Child->Absent && Port.Device.SlotBlocked && Changes == 2 && (SLOT_CONTROL & 0x400));
    }
    else
    {
        LINK_STATUS = 0x2000;
        HOST_CHECK(LbpSetFunctionPower(Child, PowerDeviceD0, PowerActionNone) == STATUS_SUCCESS);
        HOST_CHECK(Resource->PowerUsers == 1 && !Child->PowerLost && !Child->Idle.Saved);
        ServeSlot(0x100);
        HOST_CHECK(!Child->Absent && !Port.Device.SlotBlocked && Changes == 1 && Commands == Before);
    }
    LbpReleasePower(Child);
    HOST_CHECK(!Resource->PowerUsers);
    Stop();
}

static VOID
TestLostLink(BOOLEAN Controller)
{
    ULONG Before;

    MakeSlot(PciExpressRootPort, Controller ? 0x7b : 0x79, 0, FALSE);
    LINK_STATUS = 0x2000;
    ServeSlot(0x48);
    InsertTailList(&Down.Children, &First.Device.Link);
    Down.QuietOwner = &First.Device;
    First.Device.Quiet = TRUE;
    Before = Commands;
    LINK_STATUS = 0;
    ServeSlot(0x100);
    HOST_CHECK(!First.Device.Absent && !Port.Device.SlotBlocked && Changes == 1 && Commands == Before);
    LINK_STATUS = 0x2000;
    First.Device.Quiet = FALSE;
    Down.QuietOwner = NULL;
    ServeSlot(0x100);
    HOST_CHECK(!First.Device.Absent && !Port.Device.SlotBlocked && Changes == 1 && Commands == Before);

    First.Device.Idle.ColdEnabled = TRUE;
    LINK_STATUS = 0;
    ServeSlot(0x100);
    HOST_CHECK(First.Device.Absent && Port.Device.SlotBlocked && Changes == 2);
    HOST_CHECK((SLOT_CONTROL & 0x300) == 0x300);
    if (Controller)
    {
        HOST_CHECK((PowerOffControl & 0x700) == 0x500);
        HOST_CHECK(IndicatorOffTime - PowerOffTime == 1000 && Commands == Before + 2);
        HOST_CHECK(SLOT_CONTROL & 0x400);
    }
    else
        HOST_CHECK(!PowerOffControl && Waited == 100 && Commands == Before + 1);
    Before = Commands;
    Waited = 0;
    ServeSlot(0x100);
    HOST_CHECK(!Waited && Changes == 2 && Commands == Before && Port.Device.SlotBlocked);
    HOST_CHECK(!Queued && !Port.Device.Pme->Queued);
    if (Controller)
    {
        HOST_CHECK(SLOT_CONTROL & 0x400);
        SLOT_STATUS = 0;
        ServeSlot(8);
        HOST_CHECK(Changes == 3 && Port.Device.SlotBlocked && (SLOT_CONTROL & 0x400));
        LINK_STATUS = 0x2000;
        ServeSlot(0x48);
        HOST_CHECK(Waited == 100 && Changes == 4 && !(SLOT_CONTROL & 0x400));
    }
    else
    {
        LINK_STATUS = 0x2000;
        ServeSlot(0x100);
        HOST_CHECK(Waited == 100 && Changes == 3);
    }
    HOST_CHECK(!Port.Device.SlotBlocked && First.Device.Absent && (SLOT_CONTROL & 0x300) == 0x100);
    LINK_STATUS = MAXUSHORT;
    Before = Commands;
    ServeSlot(0x100);
    HOST_CHECK(!Port.Device.SlotBlocked && Commands == Before && Changes == (Controller ? 4 : 3));
    Stop();
}

static VOID
TestLink(VOID)
{
    MakeSlot(PciExpressRootPort, 0x7b, 0, FALSE);
    ServeSlot(0x48);
    HOST_CHECK(Waited == 1000 && !Changes && Port.Device.SlotBlocked);
    LINK_STATUS = 0x2000;
    ServeSlot(0x100);
    HOST_CHECK(Waited == 1100 && Changes == 1 && !Port.Device.SlotBlocked);
    InsertTailList(&Down.Children, &First.Device.Link);
    LINK_STATUS = 0;
    ServeSlot(0x100);
    HOST_CHECK(Changes == 2 && First.Device.Absent && Port.Device.SlotBlocked);
    Stop();

    MakeSlot(PciExpressRootPort, 0x40, 4, FALSE);
    HOST_CHECK(!(SLOT_CONTROL & 3));
    SLOT_STATUS = 0x104;
    HOST_CHECK(Interrupt(0, 0) && SLOT_STATUS == 4);
    Drain();
    HostRunWorkItems();
    HOST_CHECK(!Changes && !Interrupt(0, 0));
    Stop();

    MakeSlot(PciExpressRootPort, 0x7b, 0, FALSE);
    Again = 1;
    ServeSlot(1);
    HOST_CHECK(!ButtonTimer && !Ejects);
    ServeSlot(1);
    if (ButtonTimer && HostTimerSet(ButtonTimer))
    {
        HostExpireTimer(ButtonTimer);
        Drain();
    }
    Stop();
    HOST_CHECK(!Ejects);
}

static VOID
TestInterleavings(VOID)
{
    NoLinkReport = TRUE;
    MakeSlot(PciExpressRootPort, 0x7b, 0, FALSE);
    NoLinkReport = FALSE;
    HOST_CHECK(!(SLOT_CONTROL & 0x1000));
    SuppressCompletion = CompleteDuringWait = TRUE;
    ServeSlot(0x48);
    HOST_CHECK(Waited == 1110 && !CompleteDuringWait && Changes == 1);
    Stop();

    MakeSlot(PciExpressRootPort, 0x7b, 0, FALSE);
    LINK_STATUS = 0x2000;
    Again = 1;
    ServeSlot(0x49);
    HOST_CHECK(!ButtonTimer && !Changes && (SLOT_CONTROL & 0x700) == 0x700);
    ServeSlot(0x100);
    HOST_CHECK(!Changes && Port.Device.SlotBlocked);
    Stop();

    for (ULONG I = 0; I < 2; ++I)
    {
        NoLinkReport = I;
        MakeSlot(PciExpressRootPort, 0x7b, 0, FALSE);
        NoLinkReport = FALSE;
        LINK_STATUS = 0x2000;
        PullDuringSettle = TRUE;
        ServeSlot(0x48);
        HOST_CHECK(!PullDuringSettle && Port.Device.SlotBlocked && !Changes);
        Drain();
        HostRunWorkItems();
        HOST_CHECK(Port.Device.SlotBlocked && Changes == 1);
        Stop();
    }

    MakeSlot(PciExpressRootPort, 0x7b, 0, FALSE);
    FailAck = TRUE;
    LINK_STATUS = 0x2000;
    ServeSlot(0x48);
    HOST_CHECK(!FailAck && SLOT_STATUS == 0x40 && Changes == 1);
    Stop();

    MakeSlot(PciExpressRootPort, 0x7b, 0, FALSE);
    LINK_STATUS = 0x2000;
    ServeSlot(0x48);
    ServeSlot(1);
    HOST_CHECK(ButtonTimer && HostTimerSet(ButtonTimer));
    if (ButtonTimer && HostTimerSet(ButtonTimer))
    {
        HostExpireTimer(ButtonTimer);
        Drain();
        SLOT_STATUS = 0;
        HOST_CHECK(!Interrupt(0, 0));
        SLOT_STATUS = 8;
        HOST_CHECK(Interrupt(0, 0));
        HostRunWorkItems();
        HOST_CHECK(!Ejects && !HostTimerSet(ButtonTimer));
    }
    Stop();
}

/* The presence bit never shows the card, only the link does */
static VOID
TestUnwired(VOID)
{
    ColdCard = Unwired = TRUE;
    MakeSlot(PciExpressRootPort, 0x7b, 0, FALSE);
    ColdCard = Unwired = FALSE;
    HOST_CHECK(!(SLOT_CONTROL & 0x400) && !Port.Device.SlotBlocked && !Changes);
    InsertTailList(&Down.Children, &First.Device.Link);
    LINK_STATUS = 0;
    ServeSlot(0x100);
    HOST_CHECK(First.Device.Absent && Port.Device.SlotBlocked && Changes == 1 && (SLOT_CONTROL & 0x400));
    LINK_STATUS = 0x2000;
    ServeSlot(0x100);
    HOST_CHECK(!Port.Device.SlotBlocked && Changes == 2 && !(SLOT_CONTROL & 0x400));
    Stop();
}

static VOID
TestHotPlug(VOID)
{
    for (ULONG I = 0; I < 3; ++I)
    {
        MakeSlot(I == 2 ? PciExpressDownstreamSwitchPort : PciExpressRootPort, 0x7b, I ? 4 : 0, I == 2);
        HOST_CHECK(Handler && Share == !I && Vector == (I ? 0x66 : 0x60));
        HOST_CHECK((SLOT_CONTROL & 0x103b) == 0x103b);
        HOST_CHECK(*Word(&Port, CONTROL) == (I == 2 ? 5 : 13));
        if (!Handler)
            continue;
        HOST_CHECK(!Interrupt(0, 0));
        SLOT_STATUS = 0x148;
        LINK_STATUS = 0x2000;
        Again = 8;
        HOST_CHECK(Interrupt(I == 2 ? 0 : 0x1ffff, 0));
        HOST_CHECK(SLOT_STATUS == 0x40 && !Changes && Queued && !Again);
        Drain();
        HOST_CHECK(!Changes);
        HostRunWorkItems();
        HOST_CHECK(Changes == 1 && Waited >= 100 && !(SLOT_CONTROL & 0x400));
        InsertTailList(&Down.Children, &First.Device.Link);
        ServeSlot(0x108);
        HOST_CHECK(First.Device.Absent && Changes == 2);
        SLOT_STATUS = LINK_STATUS = 0;
        ServeSlot(0x108);
        HOST_CHECK(Changes == 3 && (SLOT_CONTROL & 0x400));
        Stop();
        HOST_CHECK(!(SLOT_CONTROL & 0x20));
        HOST_CHECK(Down.RemoveLock.Common.IoCount == 1);
    }
    ColdCard = TRUE;
    MakeSlot(PciExpressRootPort, 0x7b, 0, FALSE);
    ColdCard = FALSE;
    HOST_CHECK(!(SLOT_CONTROL & 0x400) && Waited == 100 && !Port.Device.SlotBlocked);
    Stop();
    TestUnwired();
    TestSlotPower();
    TestButton();
    TestCard(FALSE, FALSE, FALSE);
    TestCard(FALSE, TRUE, FALSE);
    TestCard(FALSE, FALSE, TRUE);
    TestCard(TRUE, FALSE, FALSE);
    TestSlotStop();
    TestColdLink(FALSE);
    TestColdLink(TRUE);
    TestLostLink(TRUE);
    TestLostLink(FALSE);
    TestLink();
    TestInterleavings();
}

/* Q35 pci_cfg_write trace, device_del on function 0 of a two-function e1000e card. */
static VOID
TestCardTrace(const char *Path)
{
    FILE *File = fopen(Path, "r");
    char Line[256];
    BOOLEAN Pressed = FALSE, Off = FALSE;
    unsigned int Function, Value, Disabled = 0, D3 = 0;

    HOST_CHECK(File != NULL);
    if (!File)
        return;
    while (fgets(Line, sizeof(Line), File))
    {
        if (sscanf(Line, "pci_cfg_write pcie-root-port 00:10.0 @0x6e <- %x", &Value) == 1 && (Value & 1))
            Pressed = TRUE;
        if (!Pressed)
            continue;
        if (sscanf(Line, "pci_cfg_write pcie-root-port 00:10.0 @0x6c <- %x", &Value) == 1 && (Value & 0x400))
        {
            Off = TRUE;
            break;
        }
        if (sscanf(Line, "pci_cfg_write e1000e 08:00.%u @0xa2 <- %x", &Function, &Value) == 2 &&
            Function < PCI_MAX_FUNCTION && !(Value & 0x8000))
            Disabled |= 1u << Function;
        if (sscanf(Line, "pci_cfg_write e1000e 08:00.%u @0xcc <- %x", &Function, &Value) == 2 &&
            Function < PCI_MAX_FUNCTION && (Value & 3) == 3)
            D3 |= 1u << Function;
    }
    HOST_CHECK(!ferror(File));
    fclose(File);
    HOST_CHECK(Pressed);
    HOST_CHECK(Off);
    HOST_CHECK(Disabled == 9);
    HOST_CHECK(D3 == 9);
}
