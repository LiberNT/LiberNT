/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     What the firmware hears when the system goes off, and what the HAL writes to switch it off
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "aml_host.h"
#include <libernt/drivers/acpi/acpi.h>

#define EVENTS_OFF  0xE0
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

static int LbpNotify(AML_CONTEXT *Context, AML_NODE *Node, uint64_t Code) { return 1; }
AML_NODE *LbpFirmwareRoot(VOID) { HOST_CHECK(LbpAmlOwned()); return LbpNamespace; }

VOID
LbpPowerEvents(SYSTEM_POWER_STATE State)
{
    HOST_CHECK(!LbpAmlOwned());
    EventState = State;
    Firmware("\\ORD")->Value.Number = (Firmware("\\ORD")->Value.Number << 8) | EVENTS_OFF;
}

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
    UCHAR A = 0xCC, B = 0xCC;

    ++StateRegistrations;
    HOST_CHECK(GetSleepType(PowerSystemSleeping1 + Index, &A, &B) == STATUS_NOT_SUPPORTED);
    HOST_CHECK(A == 0xCC && B == 0xCC);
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

/* \_PTS(5), then \_SI._SST(0), and only then no more events; \_TTS is never called */
static VOID
TestOrder(VOID)
{
    AML_NODE *Node;

    Firmware("\\ORD")->Value.Number = 0;
    LbpSetSystemState(&Bus, PowerSystemShutdown);
    HOST_CHECK(Read("\\ORD") == 0x5560E0 && EventState == PowerSystemShutdown);

    Firmware("\\ORD")->Value.Number = 0;
    LbpSetSystemState(&Bus, PowerSystemWorking);
    HOST_CHECK(Read("\\ORD") == 0xE0 && EventState == PowerSystemWorking);

    Node = Firmware("\\_PTS");
    memcpy(Node->Name, "HIDE", 4);
    Firmware("\\ORD")->Value.Number = 0;
    LbpSetSystemState(&Bus, PowerSystemShutdown);
    HOST_CHECK(Read("\\ORD") == 0x60E0);
    memcpy(Node->Name, "_PTS", 4);

    Bus.AmlStopping = TRUE;
    Firmware("\\ORD")->Value.Number = 0;
    LbpSetSystemState(&Bus, PowerSystemShutdown);
    HOST_CHECK(Read("\\ORD") == 0xE0);
    Bus.AmlStopping = FALSE;
    HOST_CHECK(!LbpAmlOwned());
}

int
main(void)
{
    LoadFirmware(TEST_AML);
    TestTypes();
    TestOrder();
    TestFixedHardware(FALSE, FALSE);
    TestFixedHardware(TRUE, FALSE);
    TestFixedHardware(FALSE, TRUE);
    TestReducedHardware();
    TestRefused();
    return HOST_CHECK_DONE();
}
