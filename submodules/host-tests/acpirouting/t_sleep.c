/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     What the firmware hears when the system goes off, and what the HAL writes to switch it off
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "aml_host.h"
#include <libernt/drivers/acpi/acpi.h>

#define EVENTS_OFF  0xE0
#define EVENTS_ON   0xE1
#define ACPI_MODE   0xE2
#define WAKE_ON     0xE3
#define WAKE_OFF    0xE4
#define CONTROL_A   0x604
#define CONTROL_B   0x644
#define STATUS_A    0x600
#define STATUS_B    0x640
#define REDUCED     0x700

typedef struct { ULONG Port, Width, Value; } PORT_WRITE;

static PORT_WRITE Writes[16];
static ULONG WriteCount, Registered, Flushes, StateRegistrations;
static USHORT Control[2];
static BOOLEAN InterruptsOff, FacsMissing;
static POWER_STATE_HANDLER Handler;
static FADT HalpFixedAcpiDescTable;
static FACS Facs;
static SYSTEM_POWER_STATE EventState;
static ULONG ModeRestored, ThermalWoken;

static int LbpNotify(AML_CONTEXT *Context, AML_NODE *Node, uint64_t Code) { return 1; }
AML_NODE *LbpFirmwareRoot(VOID) { HOST_CHECK(LbpAmlOwned()); return LbpNamespace; }

/* What the kernel does stands in the same list as what the firmware does */
static VOID
Note(ULONG Code)
{
    HOST_CHECK(!LbpAmlOwned());
    Firmware("\\ORD")->Value.Number = (Firmware("\\ORD")->Value.Number << 8) | Code;
}

VOID
LbpPowerEvents(SYSTEM_POWER_STATE State)
{
    EventState = State;
    Note(State == PowerSystemWorking ? EVENTS_ON : EVENTS_OFF);
}

VOID
LbpRestoreAcpiMode(VOID)
{
    ++ModeRestored;
    Note(ACPI_MODE);
}

VOID
LbpWakeThermal(PBUS_DEVICE Device)
{
    HOST_CHECK(Device == &Bus && EventState == PowerSystemWorking);
    ++ThermalWoken;
}

/* Before anything that the firmware hears of the sleep, and again once the system is back */
VOID
LbpArmSleep(SYSTEM_POWER_STATE State)
{
    HOST_CHECK(State > PowerSystemWorking && !LbpAmlOwned());
    Note(WAKE_ON);
}

VOID
LbpDisarmSleep(VOID)
{
    HOST_CHECK(EventState == PowerSystemWorking);
    Note(WAKE_OFF);
}

#include "sleep_power.h"

#undef HalInitPowerManagement
static pHalInitPowerManagement HalInitPowerManagement;
#include "ntos/bus/sleep.c"

static ULONG
ReadPort(ULONG_PTR Port, ULONG Width)
{
    HOST_CHECK(Width == 2 && (Port == CONTROL_A || Port == CONTROL_B));
    return Control[Port == CONTROL_B];
}

static VOID
WritePort(ULONG_PTR Port, ULONG Width, ULONG Value)
{
    HOST_CHECK(WriteCount < RTL_NUMBER_OF(Writes));
    if (WriteCount < RTL_NUMBER_OF(Writes))
        Writes[WriteCount++] = (PORT_WRITE){(ULONG)Port, Width, Value};
    if (Port == CONTROL_A || Port == CONTROL_B)
        Control[Port == CONTROL_B] = (USHORT)Value;
}

static ULONG
ReadMemory(ULONG_PTR Address)
{
    HOST_CHECK(!Address);
    return 0;
}

static VOID
WriteMemory(ULONG_PTR Address)
{
    HOST_CHECK(!Address);
}

static PVOID
MapFacs(ULONGLONG Address, SIZE_T Size)
{
    HOST_CHECK(Address == 0x1000 && Size == sizeof(Facs));
    return FacsMissing ? NULL : &Facs;
}

static NTSTATUS
RegisterHandler(PPOWER_STATE_HANDLER New)
{
    ++Registered;
    if (New->Type == PowerStateShutdownOff)
        Handler = *New;
    return STATUS_SUCCESS;
}

#undef READ_PORT_UCHAR
#undef READ_PORT_USHORT
#undef READ_PORT_ULONG
#undef WRITE_PORT_UCHAR
#undef WRITE_PORT_USHORT
#undef WRITE_PORT_ULONG
#undef READ_REGISTER_UCHAR
#undef READ_REGISTER_USHORT
#undef READ_REGISTER_ULONG
#undef WRITE_REGISTER_UCHAR
#undef WRITE_REGISTER_USHORT
#undef WRITE_REGISTER_ULONG
#define READ_PORT_UCHAR(p) ReadPort((ULONG_PTR)(p), 1)
#define READ_PORT_USHORT(p) ReadPort((ULONG_PTR)(p), 2)
#define READ_PORT_ULONG(p) ReadPort((ULONG_PTR)(p), 4)
#define WRITE_PORT_UCHAR(p,v) WritePort((ULONG_PTR)(p), 1, v)
#define WRITE_PORT_USHORT(p,v) WritePort((ULONG_PTR)(p), 2, v)
#define WRITE_PORT_ULONG(p,v) WritePort((ULONG_PTR)(p), 4, v)
#define READ_REGISTER_UCHAR(p) ReadMemory((ULONG_PTR)(p))
#define READ_REGISTER_USHORT(p) ReadMemory((ULONG_PTR)(p))
#define READ_REGISTER_ULONG(p) ReadMemory((ULONG_PTR)(p))
#define WRITE_REGISTER_UCHAR(p,v) WriteMemory((ULONG_PTR)(p))
#define WRITE_REGISTER_USHORT(p,v) WriteMemory((ULONG_PTR)(p))
#define WRITE_REGISTER_ULONG(p,v) WriteMemory((ULONG_PTR)(p))
#undef __wbinvd
#undef _disable
#define __wbinvd() (++Flushes)
#define _disable() (InterruptsOff = TRUE)
#undef MmMapIoSpace
#define MmMapIoSpace(a,s,c) MapFacs((ULONGLONG)(a).QuadPart, s)
#undef ZwPowerInformation
#define ZwPowerInformation(c,i,s,o,l) RegisterHandler(i)
static VOID HalpSleepDetectProcessorFeatures(VOID) { }
static BOOLEAN HalpSleepAllocateProcessors(VOID) { return TRUE; }
static BOOLEAN HalpSleepInitialized, HalpSleepHwReduced;
static PM_DISPATCH_TABLE HalpPmDispatchTable = {ACPI_PM_DISPATCH_SIGNATURE, ACPI_PM_DISPATCH_VERSION, {NULL}};

#include "hal_sleep_types.h"

static VOID
HalpSleepRegisterState(PACPI_PM_GET_SLEEP_TYPE GetSleepType, ULONG Index)
{
    static const UCHAR Types[4][2] = {{1, 1}, {0xCC, 0xCC}, {2, 3}, {4, 4}};
    UCHAR A = 0xCC, B = 0xCC;

    ++StateRegistrations;
    /* The firmware has no \_S2 */
    HOST_CHECK(GetSleepType(PowerSystemSleeping1 + Index, &A, &B) == (Index == 1 ? STATUS_NOT_SUPPORTED : STATUS_SUCCESS));
    HOST_CHECK(A == Types[Index][0] && B == Types[Index][1]);
}

#include "hal_sleep_code.h"

static VOID
Reset(VOID)
{
    WriteCount = Registered = Flushes = StateRegistrations = 0;
    InterruptsOff = FacsMissing = HalpSleepInitialized = FALSE;
    RtlZeroMemory(&Handler, sizeof(Handler));
    RtlZeroMemory(&HalpFixedAcpiDescTable, sizeof(HalpFixedAcpiDescTable));
    HalpFixedAcpiDescTable.Header.Length = sizeof(FADT);
    HalpFixedAcpiDescTable.facs = 0x1000;
    HalpFixedAcpiDescTable.pm1_evt_len = 4;
    HalpFixedAcpiDescTable.pm1a_ctrl_blk_io_port = CONTROL_A;
    HalpFixedAcpiDescTable.pm1a_evt_blk_io_port = STATUS_A;
    Facs.Signature = FACS_SIGNATURE;
    Control[0] = Control[1] = 0x2003;
    HalInitPowerManagement = HalpInitPowerManagement;
}

static BOOLEAN
Wrote(ULONG Index, ULONG Port, ULONG Width, ULONG Value)
{
    return Index < WriteCount && Writes[Index].Port == Port && Writes[Index].Width == Width && Writes[Index].Value == Value;
}

static VOID
SwitchOff(VOID)
{
    LONG volatile Number = 0;

    HOST_CHECK(Registered == 1 && Handler.Type == PowerStateShutdownOff && Handler.Handler != NULL && !Handler.RtcWake);
    HOST_CHECK(!WriteCount && !InterruptsOff);
    if (Handler.Handler)
        HOST_CHECK(Handler.Handler(Handler.Context, NULL, NULL, 1, &Number) == STATUS_SUCCESS);
    HOST_CHECK(InterruptsOff && Flushes == 1 && !Number);
}

/* The two registers take their own type, and the enable bit goes last */
static VOID
TestFixedHardware(BOOLEAN Second, BOOLEAN NoFacs)
{
    Reset();
    FacsMissing = NoFacs;
    if (Second)
    {
        HalpFixedAcpiDescTable.pm1b_ctrl_blk_io_port = CONTROL_B;
        HalpFixedAcpiDescTable.pm1b_evt_blk_io_port = STATUS_B;
    }
    LbpRegisterSleepStates(&Bus);
    HOST_CHECK(!LbpAmlOwned() && StateRegistrations == (NoFacs ? 0 : 4));
    SwitchOff();
    if (Second)
    {
        HOST_CHECK(WriteCount == 6);
        HOST_CHECK(Wrote(0, STATUS_A, 2, 0x8000) && Wrote(1, STATUS_B, 2, 0x8000));
        HOST_CHECK(Wrote(2, CONTROL_A, 2, 0x1403) && Wrote(3, CONTROL_B, 2, 0x1803));
        HOST_CHECK(Wrote(4, CONTROL_A, 2, 0x3403) && Wrote(5, CONTROL_B, 2, 0x3803));
    }
    else
    {
        HOST_CHECK(WriteCount == 3);
        HOST_CHECK(Wrote(0, STATUS_A, 2, 0x8000) && Wrote(1, CONTROL_A, 2, 0x1403) && Wrote(2, CONTROL_A, 2, 0x3403));
    }
}

static VOID
TestReducedHardware(VOID)
{
    Reset();
    HalpFixedAcpiDescTable.flags = 1u << 20;
    HalpFixedAcpiDescTable.sleep_control.AddressSpaceID = 1;
    HalpFixedAcpiDescTable.sleep_control.Address.QuadPart = REDUCED;
    HalpFixedAcpiDescTable.sleep_status.AddressSpaceID = 1;
    HalpFixedAcpiDescTable.sleep_status.Address.QuadPart = REDUCED + 1;
    LbpRegisterSleepStates(&Bus);
    SwitchOff();
    HOST_CHECK(WriteCount == 2 && Wrote(0, REDUCED + 1, 1, 0x80) && Wrote(1, REDUCED, 1, 0x34));
}

/* No register, or no usable \_S5: nothing may claim that it can switch the machine off */
static VOID
TestRefused(VOID)
{
    AML_NODE *Node = Firmware("\\_S5_");

    Reset();
    HalpFixedAcpiDescTable.pm1a_ctrl_blk_io_port = 0;
    LbpRegisterSleepStates(&Bus);
    HOST_CHECK(!Registered && !StateRegistrations);

    Reset();
    memcpy(Node->Name, "HIDE", 4);
    LbpRegisterSleepStates(&Bus);
    HOST_CHECK(!Registered && !WriteCount && StateRegistrations == 4);
    memcpy(Node->Name, "_S5_", 4);
}

static VOID
TestTypes(VOID)
{
    static const struct { PCSTR Name; BOOLEAN Valid; UCHAR A, B; } Cases[] =
    {
        {"_S5_", TRUE, 5, 6}, {"SONE", TRUE, 3, 2}, {"SBIG"}, {"SBIB"}, {"STXT"}, {"SNIL"}, {"SINT"}, {"NONE"}
    };
    UCHAR A, B;
    ULONG I;

    LbpAcquireAml();
    for (I = 0; I < RTL_NUMBER_OF(Cases); ++I)
    {
        A = B = 0xCC;
        HOST_CHECK(LbpReadSleepType(LbpNamespace, Cases[I].Name, &A, &B) == Cases[I].Valid);
        HOST_CHECK(A == (Cases[I].Valid ? Cases[I].A : 0xCC) && B == (Cases[I].Valid ? Cases[I].B : 0xCC));
    }
    LbpReleaseAml();
}

static ULONGLONG
Order(VOID)
{
    ULONGLONG Seen = Firmware("\\ORD")->Value.Number;

    Firmware("\\ORD")->Value.Number = 0;
    return Seen;
}

static VOID
Rename(PCSTR Path, PCSTR Name)
{
    memcpy(Firmware(Path)->Name, Name, 4);
}

/* \_PTS(5), then \_SI._SST(0), and only then no more events; \_TTS is never called */
static VOID
TestOff(VOID)
{
    (void)Order();
    HOST_CHECK(LbpSetSystemState(&Bus, PowerSystemShutdown) == STATUS_SUCCESS);
    HOST_CHECK(Order() == 0xE35560E0 && EventState == PowerSystemShutdown);

    /* A machine that is going off goes off, whatever its firmware says */
    Firmware("\\FAIL")->Value.Number = 1;
    HOST_CHECK(LbpSetSystemState(&Bus, PowerSystemShutdown) == STATUS_SUCCESS);
    HOST_CHECK(Order() == 0xE35560E0);
    Firmware("\\FAIL")->Value.Number = 0;

    Rename("\\_PTS", "HIDE");
    HOST_CHECK(LbpSetSystemState(&Bus, PowerSystemShutdown) == STATUS_SUCCESS);
    HOST_CHECK(Order() == 0xE360E0);
    Rename("\\HIDE", "_PTS");

    Bus.AmlStopping = TRUE;
    HOST_CHECK(LbpSetSystemState(&Bus, PowerSystemShutdown) == STATUS_SUCCESS);
    HOST_CHECK(Order() == 0xE3E0);
    Bus.AmlStopping = FALSE;
    HOST_CHECK(LbpSetSystemState(&Bus, PowerSystemUnspecified) == STATUS_INVALID_PARAMETER);
    HOST_CHECK(LbpSetSystemState(&Bus, PowerSystemMaximum) == STATUS_INVALID_PARAMETER);
    HOST_CHECK(!Order() && !LbpAmlOwned() && !ModeRestored && !ThermalWoken);
}

static VOID
TestSleepAndWake(VOID)
{
    static const struct { SYSTEM_POWER_STATE State; ULONGLONG Down, Up; } Cases[] =
    {
        {PowerSystemSleeping1, 0xE35163E0, 0xE262E17161E4},
        {PowerSystemSleeping2, 0xE35263E0, 0xE262E17261E4},
        {PowerSystemSleeping3, 0xE35363E0, 0xE262E17361E4},
        {PowerSystemHibernate, 0xE35464E0, 0xE262E17461E4},
    };
    ULONG I;

    for (I = 0; I < RTL_NUMBER_OF(Cases); ++I)
    {
        HOST_CHECK(LbpSetSystemState(&Bus, Cases[I].State) == STATUS_SUCCESS);
        HOST_CHECK(Order() == Cases[I].Down && EventState == Cases[I].State && ThermalWoken == I);
        HOST_CHECK(LbpSetSystemState(&Bus, PowerSystemWorking) == STATUS_SUCCESS);
        HOST_CHECK(Order() == Cases[I].Up && EventState == PowerSystemWorking && ThermalWoken == I + 1 && ModeRestored == I + 1);
        /* A system that did not sleep has nothing to wake from */
        HOST_CHECK(LbpSetSystemState(&Bus, PowerSystemWorking) == STATUS_SUCCESS);
        HOST_CHECK(!Order() && ThermalWoken == I + 1 && !LbpAmlOwned());
    }

    /* The system stays awake with its events on when the firmware is not ready */
    Firmware("\\FAIL")->Value.Number = 1;
    HOST_CHECK(LbpSetSystemState(&Bus, PowerSystemSleeping3) == STATUS_ACPI_INVALID_DATA);
    HOST_CHECK(Order() == 0xE353E4 && EventState == PowerSystemWorking);
    HOST_CHECK(LbpSetSystemState(&Bus, PowerSystemWorking) == STATUS_SUCCESS && !Order());
    Firmware("\\FAIL")->Value.Number = 0;
    ThermalWoken = ModeRestored = 0;
}

static ULONGLONG
Wake(VOID)
{
    HOST_CHECK(LbpSetSystemState(&Bus, PowerSystemSleeping3) == STATUS_SUCCESS);
    HOST_CHECK(Order() == 0xE35363E0);
    HOST_CHECK(LbpSetSystemState(&Bus, PowerSystemWorking) == STATUS_SUCCESS);
    return Order();
}

/* A link gets back what its routes were read from, once, after \_WAK */
static VOID
TestLinks(VOID)
{
    static const UCHAR Changed[] = {0x23, 0x00, 0x08, 0x18, 0x79, 0x00};
    BUS_HEAP Heap = {0};
    AML_CONTEXT Context;
    AML_VALUE Settings;
    AML_NODE *Link = Firmware("\\_SB.LNKA"), *Now = Firmware("\\_SB.LNKA.NOW_");
    ULONG Pins = Link->Pins;
    UCHAR Before[32];

    LbpAcquireAml();
    LbpOpenContext(&Context, &Heap);
    HOST_CHECK(LbpValue(&Context, Link, "_CRS", &Settings) && Settings.Kind == AmlBuffer && Settings.Size == sizeof(Changed));
    memcpy(Before, Settings.Bytes, Settings.Size);
    LbpRememberLink(Link, &Settings);
    LbpRememberLink(Link, &Settings);
    /* This one cannot be set */
    LbpRememberLink(Firmware("\\_SB.LNKB"), &Settings);
    memset(Settings.Bytes, 0, Settings.Size);
    LbpFreeHeap(&Heap);
    LbpReleaseAml();
    HOST_CHECK(LbpLinks && !LbpLinks->Next && LbpLinks->Node == Link);
    HOST_CHECK(Link->Pins == Pins + (Link->Table != NULL));

    HOST_CHECK(Now->Value.Kind == AmlBuffer && Now->Value.Size == sizeof(Changed));
    memcpy(Now->Value.Bytes, Changed, sizeof(Changed));
    HOST_CHECK(Wake() == 0xE262E173D161E4);
    HOST_CHECK(Now->Value.Size == sizeof(Changed) && !memcmp(Now->Value.Bytes, Before, sizeof(Changed)));
    ExFreePoolWithTag(LbpLinks, BUS_TAG);
    LbpLinks = NULL;
}

/* Only a resource that is off and still used is switched on, in resource order */
static VOID
TestPowerResources(VOID)
{
    AML_NODE *A = Firmware("\\_SB.PWRA"), *B = Firmware("\\_SB.PWRB"), *C = Firmware("\\_SB.PWRC");

    A->PowerUsers = 2;
    B->PowerUsers = 1;
    HOST_CHECK(Wake() == 0xE262E17361E4);

    Firmware("\\STAA")->Value.Number = Firmware("\\STAB")->Value.Number = Firmware("\\STAC")->Value.Number = 0;
    HOST_CHECK(Wake() == 0xE262E173A1B161E4);
    HOST_CHECK(Read("\\STAA") == 1 && Read("\\STAB") == 1 && !Read("\\STAC"));
    HOST_CHECK(A->PowerUsers == 2 && B->PowerUsers == 1 && !C->PowerUsers);

    Firmware("\\STAB")->Value.Number = 0;
    HOST_CHECK(Wake() == 0xE262E173B161E4);
    HOST_CHECK(!A->PowerTransition && !B->PowerTransition && !C->PowerTransition);
    A->PowerUsers = B->PowerUsers = 0;
}

int
main(void)
{
    LoadFirmware(TEST_AML);
    TestTypes();
    TestOff();
    TestSleepAndWake();
    TestLinks();
    TestPowerResources();
    TestFixedHardware(FALSE, FALSE);
    TestFixedHardware(TRUE, FALSE);
    TestFixedHardware(FALSE, TRUE);
    TestReducedHardware();
    TestRefused();
    return HOST_CHECK_DONE();
}
