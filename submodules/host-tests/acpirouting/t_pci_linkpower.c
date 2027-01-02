/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Drive PCI Express link policy, retraining and context loss with a register model
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/bus/bus.h"
#include <libernt/drivers/acpi/acpi.h>
#include <initguid.h>
#undef __WDMGUID_H
#include "ntos/bus/pcifunc.c"
#include "ntos/bus/pcicap.c"
#include <hostrt.h>

#define EXPRESS 0x80
#define CONTROL (EXPRESS + 0x10)
#define STATUS (EXPRESS + 0x12)
#define L1_CONTROL 0x108
#define L0S 1
#define L1 2
#define RETRAIN 0x20
#define COMMON 0x40
#define CLOCK_PM 0x100
#define TRAINING 0x800
#define SLOT_CLOCK 0x1000
#define ACTIVE 0x2000
#define WORD(I, Offset) (*(PUSHORT)&Space[I][Offset])
#define DWORD_AT(I, Offset) (*(PULONG)&Space[I][Offset])
#define CTRL(I) WORD(I, CONTROL)
#define CAPS(I) DWORD_AT(I, EXPRESS + 12)
#define TOLERANCE(I) DWORD_AT(I, EXPRESS + 4)
#define SUB(I) DWORD_AT(I, L1_CONTROL)
#define PORT 0
#define FIRST 1
#define SECOND 2

HAL_DISPATCH HalDispatchTable;
const GUID GUID_PCIEXPRESS_ASPM_POLICY = {0xee12f906, 0xd277, 0x404b, {0xb6, 0xda, 0xe5, 0xfa, 0x1a, 0x57, 0x6d, 0xf5}};
static FADT Fixed;
static BUS_DEVICE RootBus, Bus, Dev[5], Switch, Leaf;
static UCHAR Space[5][PCI_EXTENDED_CONFIG_LENGTH];
static PPOWER_SETTING_CALLBACK Notify;
static PVOID Argument;
static ULONG Policy, Writes, Retrains, Delays, Errors, RemoveAt, RejectAt;
static BOOLEAN Stuck, Gone, NewLatency, Hidden, LostRead;

static PVOID NTAPI
Table(ULONG Signature, PCSTR OemId, PCSTR OemTableId)
{
    HOST_CHECK(Signature == FADT_SIGNATURE);
    return &Fixed;
}

NTSTATUS NTAPI
PoRegisterPowerSettingCallback(PDEVICE_OBJECT Object, LPCGUID Id, PPOWER_SETTING_CALLBACK Routine, PVOID Context, PVOID *Handle)
{
    HOST_CHECK(!Object && !Notify && Routine && IsEqualGUID(Id, &GUID_PCIEXPRESS_ASPM_POLICY));
    Notify = Routine;
    Argument = Context;
    if (Handle)
        *Handle = &Policy;
    return STATUS_SUCCESS;
}

BOOLEAN NTAPI
PopReadPowerSetting(LPCGUID Id, PVOID Value, ULONG Length)
{
    HOST_CHECK(IsEqualGUID(Id, &GUID_PCIEXPRESS_ASPM_POLICY) && Length == sizeof(Policy));
    memcpy(Value, &Policy, Length);
    return Policy != MAXULONG;
}

NTSTATUS NTAPI
KeWaitForSingleObject(PVOID Object, KWAIT_REASON Reason, KPROCESSOR_MODE Mode, BOOLEAN Alertable, PLARGE_INTEGER Timeout)
{
    PKMUTEX Lock = Object;

    HOST_CHECK(!Lock->OwnerThread && !Timeout && KeGetCurrentIrql() == PASSIVE_LEVEL);
    Lock->OwnerThread = KeGetCurrentThread();
    return STATUS_SUCCESS;
}

LONG NTAPI
KeReleaseMutex(PKMUTEX Lock, BOOLEAN Wait)
{
    HOST_CHECK(Lock->OwnerThread == KeGetCurrentThread());
    Lock->OwnerThread = NULL;
    return 0;
}

NTSTATUS NTAPI
KeDelayExecutionThread(KPROCESSOR_MODE Mode, BOOLEAN Alertable, PLARGE_INTEGER Interval)
{
    HOST_CHECK(Interval->QuadPart < 0 && !Alertable && Mode == KernelMode);
    ++Delays;
    if (!Stuck && (WORD(PORT, STATUS) & TRAINING))
    {
        WORD(PORT, STATUS) &= ~TRAINING;
        if (NewLatency)
            CAPS(FIRST) |= 7 << 15;
    }
    return STATUS_SUCCESS;
}

ULONG
DbgPrintEx(ULONG Component, ULONG Level, PCSTR Format, ...)
{
    if (strstr(Format, "retrain"))
        ++Errors;
    return 0;
}

BOOLEAN LbpWakeStopped(PBUS_DEVICE Device) { return Device->Wake.Removed; }
VOID LbpSaveMessages(PBUS_DEVICE Device) { }
NTSTATUS LbpRestoreMessages(PBUS_DEVICE Device) { return STATUS_SUCCESS; }
BOOLEAN LbpDebuggerPath(PBUS_DEVICE Device) { return FALSE; }

ULONG NTAPI
HalGetBusDataByOffset(BUS_DATA_TYPE Type, ULONG Number, ULONG Slot, PVOID Data, ULONG Offset, ULONG Size)
{
    HOST_CHECK(Type == PCIConfiguration && Number == 1 && Offset == 0 && Size <= sizeof(ULONG));
    memset(Data, Hidden ? 1 : 0xff, Size);
    return Size;
}

BOOLEAN
LbpConfig(PBUS_DEVICE Device, ULONG Offset, PVOID Data, ULONG Size, BOOLEAN Write)
{
    ULONG I;

    for (I = 0; I < RTL_NUMBER_OF(Dev) && Device != &Dev[I]; ++I)
        ;
    if (I == RTL_NUMBER_OF(Dev) || !Size || Size > PCI_EXTENDED_CONFIG_LENGTH || Offset > PCI_EXTENDED_CONFIG_LENGTH - Size)
    {
        HOST_CHECK(FALSE);
        return FALSE;
    }
    if (Gone || Device->Absent)
    {
        HOST_CHECK(!Write);
        return FALSE;
    }
    if (!Write)
    {
        if (LostRead && Writes && Offset == CONTROL)
        {
            LostRead = FALSE;
            memset(Data, 0xff, Size);
            return TRUE;
        }
        memcpy(Data, &Space[I][Offset], Size);
        return TRUE;
    }
    if (Offset == CONTROL || Offset == L1_CONTROL)
    {
        HOST_CHECK(Device->Lock.OwnerThread == KeGetCurrentThread());
        HOST_CHECK(!(WORD(PORT, STATUS) & TRAINING) && (WORD(PORT, STATUS) & ACTIVE));
        ++Writes;
        if (RejectAt == Writes)
            return FALSE;
        if (Offset == CONTROL)
        {
            USHORT Next = *(PUSHORT)Data;

            HOST_CHECK(Size == 2);
            if (I == PORT && !(Next & L1))
                HOST_CHECK(!((CTRL(FIRST) | CTRL(SECOND)) & L1));
            if ((I == FIRST || I == SECOND) && (Next & L1))
                HOST_CHECK(CTRL(PORT) & L1);
            if (Next & RETRAIN)
            {
                HOST_CHECK(I == PORT && !((Next ^ CTRL(FIRST)) & COMMON));
                HOST_CHECK(!((Next | CTRL(FIRST)) & (L0S | L1)));
                WORD(PORT, STATUS) |= TRAINING;
                ++Retrains;
            }
            CTRL(I) = Next & ~RETRAIN;
        }
        else
        {
            ULONG Next = *(PULONG)Data;

            HOST_CHECK(Size == 4 && (I == FIRST || I == PORT));
            HOST_CHECK(!((CTRL(FIRST) | CTRL(PORT)) & L1));
            HOST_CHECK(!((Next ^ SUB(I)) & ~0xcu));
            HOST_CHECK(!(Next & 4));
            if (I == FIRST && (Next & 8))
                HOST_CHECK(SUB(PORT) & 8);
            if (I == PORT && !(Next & 8))
                HOST_CHECK(!(SUB(FIRST) & 8));
            SUB(I) = Next;
        }
        if (RemoveAt == Writes)
        {
            WORD(PORT, STATUS) = 0;
            Gone = TRUE;
        }
    }
    else if (Offset == EXPRESS + 8 && (*(PUSHORT)Data & 0x8000))
        CTRL(I) = 0;
    else
    {
        if (Offset == 0x54 && (WORD(I, Offset) & 3) == 3 && !(*(PUSHORT)Data & 3))
            CTRL(I) = 0;
        memcpy(&Space[I][Offset], Data, Size);
    }
    return TRUE;
}

static VOID
AddBus(PBUS_DEVICE Fdo, PBUS_DEVICE Bridge, ULONG Number)
{
    memset(Fdo, 0, sizeof(*Fdo));
    Fdo->Fdo = Fdo->Pci = Fdo->Started = Fdo->NativeExpress = TRUE;
    Fdo->BusNumber = Number;
    Fdo->Bridge = Bridge;
    InitializeListHead(&Fdo->Link);
    InitializeListHead(&Fdo->Children);
    IoInitializeRemoveLock(&Fdo->RemoveLock, 0, 0, 0);
    LbpListBus(Fdo, TRUE);
}

static VOID
AddDevice(ULONG I, PBUS_DEVICE Parent, UCHAR Type, UCHAR Function)
{
    PBUS_DEVICE Device = &Dev[I];

    Device->Parent = Parent;
    Device->Bridge = Parent->Bridge;
    Device->BusNumber = Parent->BusNumber;
    Device->Pci = Device->NativeExpress = Device->Started = Device->Reported = TRUE;
    Device->SlotNumber.u.bits.FunctionNumber = Function;
    Device->Wake.ExpressType = Type;
    Device->PowerState = PowerDeviceD0;
    Device->Self = (PDEVICE_OBJECT)Device;
    IoInitializeRemoveLock(&Device->RemoveLock, 0, 0, 0);
    InsertTailList(&Parent->Children, &Device->Link);
    DWORD_AT(I, 0) = 0x12340001u + I + 1;
    WORD(I, 6) = PCI_STATUS_CAPABILITIES_LIST;
    Space[I][0x0e] = Type >= PciExpressRootPort ? PCI_BRIDGE_TYPE : PCI_DEVICE_TYPE;
    Space[I][0x34] = 0x50;
    Space[I][0x50] = PCI_CAPABILITY_ID_POWER_MANAGEMENT;
    Space[I][0x51] = EXPRESS;
    Space[I][EXPRESS] = PCI_CAPABILITY_ID_PCI_EXPRESS;
    WORD(I, EXPRESS + 2) = 2 | Type << 4;
    TOLERANCE(I) = (7 << 6) | (7 << 9) | (1 << 28);
    CAPS(I) = 0x11 | (3 << 10) | (1 << 15) | (Type == PciExpressRootPort || Type == PciExpressDownstreamSwitchPort ? 1 << 20 : 1 << 18);
    WORD(I, STATUS) = 0x11 | ACTIVE;
    memcpy(&Device->PciConfig, Space[I], sizeof(Device->PciConfig));
}

static VOID
Setup(USHORT Flags)
{
    Notify = NULL;
    Policy = MAXULONG;
    Writes = Retrains = Delays = Errors = RemoveAt = RejectAt = 0;
    Stuck = Gone = NewLatency = Hidden = LostRead = FALSE;
    memset(Dev, 0, sizeof(Dev));
    memset(Space, 0, sizeof(Space));
    Fixed.Header.Length = sizeof(Fixed);
    Fixed.Header.Revision = 6;
    Fixed.boot_arch = Flags;
    HalGetCachedAcpiTable = Table;
    LbpInitializeBusList();
    AddBus(&RootBus, NULL, 0);
    AddDevice(PORT, &RootBus, PciExpressRootPort, 0);
    AddBus(&Bus, &Dev[PORT], 1);
    AddDevice(FIRST, &Bus, PciExpressEndpoint, 0);
}

static VOID
Set(ULONG Value)
{
    Policy = Value;
    if (Notify)
        HOST_CHECK(Notify(&GUID_PCIEXPRESS_ASPM_POLICY, &Value, sizeof(Value), Argument) == STATUS_SUCCESS);
    HOST_CHECK(!LbpPciBusLock.OwnerThread && !Bus.Lock.OwnerThread && !RootBus.Lock.OwnerThread);
    for (ULONG I = 0; I < RTL_NUMBER_OF(Dev); ++I)
    {
        HOST_CHECK(!Dev[I].Lock.OwnerThread);
        if (Dev[I].Pci)
            HOST_CHECK(Dev[I].RemoveLock.Common.IoCount == (Dev[I].Quiet ? 2 : 1));
    }
}

static VOID
CheckPolicy(VOID)
{
    Setup(0);
    HOST_CHECK(Notify != NULL);
    CTRL(PORT) = 0x80 | L1;
    CTRL(FIRST) = 0x200 | L1;
    HOST_CHECK(LbpSetFunctionPower(&Dev[FIRST], PowerDeviceD0, PowerActionNone) == STATUS_SUCCESS);
    HOST_CHECK(!Writes && CTRL(FIRST) == 0x202 && CTRL(PORT) == 0x82);
    Set(3);
    HOST_CHECK(!Writes);
    Set(1);
    HOST_CHECK(CTRL(PORT) == 0x81 && CTRL(FIRST) == 0x301);
    Set(2);
    HOST_CHECK(CTRL(PORT) == 0x83 && CTRL(FIRST) == 0x303);
    Writes = 0;
    Set(2);
    HOST_CHECK(!Writes);
    Set(0);
    HOST_CHECK(CTRL(PORT) == 0x80 && CTRL(FIRST) == 0x200);

    Setup(0);
    CTRL(FIRST) = 0x103;
    CTRL(PORT) = 3;
    HOST_CHECK(LbpSetFunctionPower(&Dev[FIRST], PowerDeviceD3, PowerActionNone) == STATUS_SUCCESS);
    HOST_CHECK(LbpSetFunctionPower(&Dev[FIRST], PowerDeviceD0, PowerActionNone) == STATUS_SUCCESS);
    HOST_CHECK(CTRL(FIRST) == 0x103 && CTRL(PORT) == 3);

    Setup(0x10);
    CTRL(FIRST) = CLOCK_PM;
    Set(2);
    Set(0);
    HOST_CHECK(!Writes && CTRL(FIRST) == CLOCK_PM);
    HOST_CHECK(LbpSetFunctionSystem(&Dev[FIRST], PowerSystemSleeping3) == STATUS_SUCCESS);
    CTRL(FIRST) = 0x80;
    HOST_CHECK(LbpSetFunctionSystem(&Dev[FIRST], PowerSystemWorking) == STATUS_SUCCESS);
    HOST_CHECK(!Writes && CTRL(FIRST) == 0x80);

    Setup(0);
    Dev[FIRST].Wake.Removed = TRUE;
    Set(2);
    HOST_CHECK(!Writes);
    Dev[FIRST].Wake.Removed = FALSE;
    Dev[FIRST].RemoveLock.Common.Removed = TRUE;
    Set(2);
    HOST_CHECK(!Writes);
    Dev[FIRST].RemoveLock.Common.Removed = FALSE;
    Dev[PORT].SlotBlocked = TRUE;
    Set(2);
    HOST_CHECK(!Writes);
    Dev[PORT].SlotBlocked = FALSE;
    Dev[FIRST].Missing = TRUE;
    Set(2);
    HOST_CHECK(!Writes);

    Setup(0);
    Bus.NativeExpress = FALSE;
    Set(2);
    HOST_CHECK(!Writes);
    Setup(0);
    WORD(PORT, STATUS) &= ~ACTIVE;
    Set(2);
    HOST_CHECK(!Writes);
    WORD(PORT, STATUS) |= ACTIVE;
    Bus.HotPlugged = TRUE;
    Dev[PORT].NativeSlot = TRUE;
    HOST_CHECK(LbpSetFunctionPower(&Dev[FIRST], PowerDeviceD0, PowerActionNone) == STATUS_SUCCESS);
    HOST_CHECK(CTRL(PORT) == 3 && CTRL(FIRST) == 0x103);

    Setup(0);
    Bus.HotPlugged = TRUE;
    Dev[PORT].NativeSlot = TRUE;
    HOST_CHECK(LbpSetFunctionPower(&Dev[FIRST], PowerDeviceD0, PowerActionNone) == STATUS_SUCCESS);
    HOST_CHECK(!CTRL(PORT) && CTRL(FIRST) == CLOCK_PM);

    Setup(0);
    CTRL(PORT) = L0S;
    Bus.HotPlugged = TRUE;
    Dev[PORT].NativeSlot = TRUE;
    HOST_CHECK(LbpSetFunctionPower(&Dev[FIRST], PowerDeviceD0, PowerActionNone) == STATUS_SUCCESS);
    HOST_CHECK(CTRL(PORT) == L0S && CTRL(FIRST) == CLOCK_PM);

    Setup(0);
    CTRL(FIRST) = L0S;
    HOST_CHECK(LbpSetFunctionPower(&Dev[FIRST], PowerDeviceD3, PowerActionNone) == STATUS_SUCCESS);
    HOST_CHECK(LbpSetFunctionPower(&Dev[FIRST], PowerDeviceD0, PowerActionNone) == STATUS_SUCCESS);
    HOST_CHECK(!CTRL(PORT) && CTRL(FIRST) == L0S);
}

static VOID
CheckLatency(VOID)
{
    Setup(0);
    TOLERANCE(FIRST) = 0;
    Set(2);
    HOST_CHECK(CTRL(PORT) == L0S && CTRL(FIRST) == (CLOCK_PM | L0S));
    CAPS(PORT) |= 1 << 12;
    CAPS(FIRST) &= ~(1 << 15);
    CAPS(PORT) &= ~(1 << 15);
    Set(2);
    HOST_CHECK(CTRL(PORT) == L1 && CTRL(FIRST) == (CLOCK_PM | L1));
    CAPS(PORT) &= ~(1 << 11);
    Set(2);
    HOST_CHECK(!CTRL(PORT) && CTRL(FIRST) == CLOCK_PM);

    Setup(0);
    Space[FIRST][0x0e] = Dev[FIRST].PciConfig.HeaderType = PCI_MULTIFUNCTION;
    AddDevice(SECOND, &Bus, PciExpressEndpoint, 3);
    CAPS(SECOND) &= ~((1 << 18) | (1 << 10));
    CTRL(FIRST) = CLOCK_PM;
    Set(2);
    HOST_CHECK(CTRL(FIRST) == L1 && CTRL(SECOND) == L1 && CTRL(PORT) == L1);
    CAPS(SECOND) = CAPS(FIRST);
    TOLERANCE(SECOND) = 0;
    Set(2);
    HOST_CHECK(CTRL(FIRST) == 0x101 && CTRL(SECOND) == 0x101 && CTRL(PORT) == L0S);
    Writes = 0;
    Hidden = TRUE;
    Set(0);
    HOST_CHECK(!Writes);
    Hidden = FALSE;
    RemoveEntryList(&Dev[FIRST].Link);
    InsertTailList(&Bus.Children, &Dev[FIRST].Link);
    Set(0);
    HOST_CHECK(!CTRL(PORT) && !CTRL(FIRST) && !CTRL(SECOND));
    Writes = 0;
    RejectAt = 3;
    TOLERANCE(SECOND) = 7 << 9;
    Set(2);
    HOST_CHECK(!CTRL(PORT) && !CTRL(FIRST) && !CTRL(SECOND));
    Set(2);
    HOST_CHECK(CTRL(PORT) == 3 && CTRL(FIRST) == 0x103 && CTRL(SECOND) == 0x103);
}

static VOID
CheckSwitch(VOID)
{
    Setup(0);
    Dev[FIRST].Wake.ExpressType = PciExpressUpstreamSwitchPort;
    Space[FIRST][0x0e] = Dev[FIRST].PciConfig.HeaderType = PCI_BRIDGE_TYPE;
    WORD(FIRST, EXPRESS + 2) = 2 | PciExpressUpstreamSwitchPort << 4;
    AddBus(&Switch, &Dev[FIRST], 2);
    AddDevice(3, &Switch, PciExpressDownstreamSwitchPort, 0);
    AddBus(&Leaf, &Dev[3], 3);
    AddDevice(4, &Leaf, PciExpressEndpoint, 0);
    TOLERANCE(4) = 1 << 9;
    Set(2);
    HOST_CHECK(CTRL(PORT) == L0S && CTRL(FIRST) == 0x101);
    HOST_CHECK(CTRL(3) == 3 && CTRL(4) == 0x103);
    TOLERANCE(4) = 2 << 9;
    Set(2);
    HOST_CHECK(CTRL(PORT) == 3 && CTRL(FIRST) == 0x103);
    WORD(PORT, STATUS) = 0;
    Writes = 0;
    Set(0);
    HOST_CHECK(!Writes);
    WORD(PORT, STATUS) = 0x11 | ACTIVE;
    Set(0);
    HOST_CHECK(!CTRL(PORT) && !CTRL(FIRST) && !CTRL(3) && !CTRL(4));
}

static VOID
CheckClock(VOID)
{
    Setup(0);
    WORD(PORT, STATUS) |= SLOT_CLOCK;
    Set(2);
    HOST_CHECK(!Retrains && !(CTRL(PORT) & COMMON));
    WORD(FIRST, STATUS) |= SLOT_CLOCK;
    NewLatency = TRUE;
    TOLERANCE(FIRST) = 2 << 9;
    Set(2);
    HOST_CHECK(Retrains == 1 && Delays && CTRL(PORT) == 0x41 && CTRL(FIRST) == 0x141);
    Set(2);
    HOST_CHECK(Retrains == 1);
    WORD(PORT, STATUS) &= ~SLOT_CLOCK;
    Set(2);
    HOST_CHECK(Retrains == 2 && !(CTRL(PORT) & COMMON) && !(CTRL(FIRST) & COMMON));

    Setup(0);
    WORD(PORT, STATUS) |= SLOT_CLOCK;
    WORD(FIRST, STATUS) |= SLOT_CLOCK;
    Stuck = TRUE;
    Set(2);
    HOST_CHECK(Retrains == 1 && Delays && Delays <= 100 && Errors == 1);
    HOST_CHECK(!((CTRL(PORT) | CTRL(FIRST)) & 3));
    Writes = 0;
    Set(2);
    HOST_CHECK(!Writes);

    Setup(0);
    WORD(PORT, STATUS) |= SLOT_CLOCK;
    WORD(FIRST, STATUS) |= SLOT_CLOCK;
    RejectAt = 2;
    Set(2);
    HOST_CHECK(!CTRL(PORT) && !CTRL(FIRST));
    Set(2);
    HOST_CHECK(CTRL(PORT) == 0x43 && CTRL(FIRST) == 0x143);

    Setup(0);
    CTRL(PORT) = 0x80;
    LostRead = TRUE;
    Set(2);
    HOST_CHECK(CTRL(PORT) == 0x80 && !CTRL(FIRST));

    Setup(0);
    RemoveAt = 1;
    Set(2);
    HOST_CHECK(Gone && Writes == 1 && !CTRL(FIRST));
    Setup(0);
    RejectAt = 2;
    Set(2);
    HOST_CHECK(!CTRL(FIRST) && !CTRL(PORT));
    Set(2);
    HOST_CHECK(CTRL(FIRST) == 0x103 && CTRL(PORT) == 3);
}

static VOID
CheckSubstates(VOID)
{
    Setup(0);
    for (ULONG I = 0; I <= FIRST; ++I)
    {
        DWORD_AT(I, 0x100) = 0x1001e;
        DWORD_AT(I, 0x104) = 0x1f;
        SUB(I) = 0x123401;
        DWORD_AT(I, 0x10c) = 0x29;
    }
    Set(2);
    HOST_CHECK(SUB(FIRST) == 0x123409 && SUB(PORT) == 0x123409 && CTRL(PORT) == 3);
    Set(0);
    HOST_CHECK(SUB(FIRST) == 0x123401 && SUB(PORT) == 0x123401);
    Writes = 0;
    RejectAt = 2;
    Set(2);
    HOST_CHECK(SUB(FIRST) == 0x123401 && SUB(PORT) == 0x123401 && !CTRL(PORT) && !CTRL(FIRST));
    DWORD_AT(FIRST, 0x104) &= ~8u;
    Set(2);
    HOST_CHECK(SUB(FIRST) == 0x123401 && SUB(PORT) == 0x123401);
    HOST_CHECK(DWORD_AT(FIRST, 0x10c) == 0x29 && DWORD_AT(PORT, 0x10c) == 0x29);
    SUB(FIRST) |= 4;
    SUB(PORT) |= 4;
    Set(2);
    HOST_CHECK(SUB(FIRST) == 0x123401 && SUB(PORT) == 0x123401);
    DWORD_AT(FIRST, 0x100) = 0x10010001;
    Set(2);
    HOST_CHECK(!((CTRL(FIRST) | CTRL(PORT)) & L1));
}

static VOID
CheckResume(VOID)
{
    PBUS_DEVICE Device = &Dev[FIRST];

    Setup(0);
    Set(2);
    HOST_CHECK(LbpSetFunctionPower(Device, PowerDeviceD3, PowerActionNone) == STATUS_SUCCESS);
    Writes = 0;
    Set(0);
    HOST_CHECK(!Writes);
    HOST_CHECK(LbpSetFunctionPower(Device, PowerDeviceD0, PowerActionNone) == STATUS_SUCCESS);
    HOST_CHECK(!CTRL(FIRST) && !CTRL(PORT));
    HOST_CHECK(LbpSetFunctionSystem(Device, PowerSystemSleeping3) == STATUS_SUCCESS);
    Set(2);
    HOST_CHECK(LbpSetFunctionSystem(Device, PowerSystemWorking) == STATUS_SUCCESS);
    HOST_CHECK(CTRL(FIRST) == 0x103 && CTRL(PORT) == 3);
    HOST_CHECK(LbpEnterQuietLink(Device) == STATUS_SUCCESS);
    CTRL(FIRST) = CTRL(PORT) = 0;
    Writes = 0;
    Set(1);
    HOST_CHECK(!Writes);
    HOST_CHECK(LbpExitQuietLink(Device) == STATUS_SUCCESS);
    HOST_CHECK(CTRL(FIRST) == 0x101 && CTRL(PORT) == 1);
    HOST_CHECK(LbpReset(Device, FunctionLevelDeviceReset, 0, NULL) == STATUS_SUCCESS);
    HOST_CHECK(CTRL(FIRST) == 0x101 && CTRL(PORT) == 1);

    Setup(0);
    Set(2);
    HOST_CHECK(LbpSetFunctionPower(Device, PowerDeviceD3, PowerActionNone) == STATUS_SUCCESS);
    WORD(PORT, STATUS) = 0;
    Writes = 0;
    HOST_CHECK(LbpSetFunctionPower(Device, PowerDeviceD0, PowerActionNone) == STATUS_SUCCESS);
    HOST_CHECK(!Writes && !CTRL(FIRST));
    WORD(PORT, STATUS) = ACTIVE | 0x11;
    HOST_CHECK(LbpSetFunctionPower(Device, PowerDeviceD0, PowerActionNone) == STATUS_SUCCESS);
    HOST_CHECK(CTRL(FIRST) == 0x103);

    Setup(0);
    Set(2);
    HOST_CHECK(LbpSetFunctionSystem(Device, PowerSystemSleeping3) == STATUS_SUCCESS);
    HOST_CHECK(LbpSetFunctionSystem(&Dev[PORT], PowerSystemSleeping3) == STATUS_SUCCESS);
    CTRL(FIRST) = CTRL(PORT) = 0;
    Writes = 0;
    HOST_CHECK(LbpSetFunctionSystem(Device, PowerSystemWorking) == STATUS_SUCCESS);
    HOST_CHECK(!Writes);
    HOST_CHECK(LbpSetFunctionSystem(&Dev[PORT], PowerSystemWorking) == STATUS_SUCCESS);
    HOST_CHECK(CTRL(FIRST) == 0x103 && CTRL(PORT) == 3);
}

int
main(void)
{
    CheckPolicy();
    CheckLatency();
    CheckSwitch();
    CheckClock();
    CheckSubstates();
    CheckResume();
    return HOST_CHECK_DONE();
}
