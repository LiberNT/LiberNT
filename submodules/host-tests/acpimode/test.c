/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests that the HAL moves legacy-mode firmware to ACPI mode and leaves ACPI-mode firmware alone
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#include <stdio.h>
#include <string.h>

BOOLEAN NTAPI HalpAcpiSwitchToAcpiMode(ULONG SmiCommandPort, UCHAR AcpiEnableValue, UCHAR AcpiDisableValue,
                                       ULONG Pm1aControlPort, BOOLEAN HardwareReduced);
BOOLEAN NTAPI HalpAcpiEnterAcpiModeFromFadt(PFADT Fadt);

#define SMI_CMD     0xB2
#define PM1A_CNT    0x404
#define X_PM1A_CNT  0x1804
#define SCI_EN      0x0001
#define NEVER       0xFFFFFFFFu

static int Checks;
static int Failures;
static USHORT Pm1aControl;
static ULONG StallsBeforeSci;
static ULONG Stalls;
static ULONG StalledMicroseconds;
static ULONG Writes;
static UCHAR LastWrite;
static ULONG LastWritePort;
static ULONG Reads;
static ULONG BadAccesses;
static UCHAR FirmwareEnableValue;
static ULONG Pm1aPort = PM1A_CNT;

#define CHECK(condition) \
    do { \
        Checks++; \
        if (!(condition)) { \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition); \
            Failures++; \
        } \
    } while (0)

USHORT
READ_PORT_USHORT(PUSHORT Port)
{
    Reads++;
    if ((ULONG_PTR)Port != Pm1aPort)
        BadAccesses++;
    return Pm1aControl;
}

VOID
WRITE_PORT_UCHAR(PUCHAR Port, UCHAR Value)
{
    Writes++;
    LastWrite = Value;
    LastWritePort = (ULONG)(ULONG_PTR)Port;
    if ((ULONG_PTR)Port != SMI_CMD)
        BadAccesses++;
    if (Value == FirmwareEnableValue && StallsBeforeSci == 0)
        Pm1aControl |= SCI_EN;
}

VOID
NTAPI
KeStallExecutionProcessor(ULONG MicroSeconds)
{
    Stalls++;
    StalledMicroseconds += MicroSeconds;
    if (Writes != 0 && StallsBeforeSci != NEVER && Stalls >= StallsBeforeSci)
        Pm1aControl |= SCI_EN;
}

static
VOID
Reset(USHORT Control, UCHAR EnableValue, ULONG Delay)
{
    Pm1aControl = Control;
    FirmwareEnableValue = EnableValue;
    StallsBeforeSci = Delay;
    Stalls = StalledMicroseconds = Writes = Reads = BadAccesses = 0;
    LastWrite = 0;
    LastWritePort = 0;
    Pm1aPort = PM1A_CNT;
}

static
VOID
MakeFadt(PFADT Fadt, ULONG Length)
{
    memset(Fadt, 0, sizeof(*Fadt));
    Fadt->Header.Signature = FADT_SIGNATURE;
    Fadt->Header.Length = Length;
    Fadt->smi_cmd_io_port = SMI_CMD;
    Fadt->acpi_on_value = 0xA0;
    Fadt->acpi_off_value = 0xA1;
    Fadt->pm1a_ctrl_blk_io_port = PM1A_CNT;
    if (Length >= RTL_SIZEOF_THROUGH_FIELD(FADT, pm1_ctrl_len))
        Fadt->pm1_ctrl_len = 2;
}

static
VOID
SetXPm1aControl(PFADT Fadt, UCHAR AddressSpace, LONGLONG Address)
{
    Fadt->x_pm1a_ctrl_blk.AddressSpaceID = AddressSpace;
    Fadt->x_pm1a_ctrl_blk.BitWidth = 16;
    Fadt->x_pm1a_ctrl_blk.Address.QuadPart = Address;
}

int
main(void)
{
    FADT Fadt;

    /* Firmware already in ACPI mode: nothing is written */
    Reset(SCI_EN, 0xA0, 0);
    CHECK(HalpAcpiSwitchToAcpiMode(SMI_CMD, 0xA0, 0xA1, PM1A_CNT, FALSE));
    CHECK(Writes == 0);
    CHECK(Stalls == 0);
    CHECK(BadAccesses == 0);

    /* Legacy mode, SCI_EN set as the SMI handler returns (the VAIO Type P BIOS) */
    Reset(0, 0xA0, 0);
    CHECK(HalpAcpiSwitchToAcpiMode(SMI_CMD, 0xA0, 0xA1, PM1A_CNT, FALSE));
    CHECK(Writes == 1);
    CHECK(LastWritePort == SMI_CMD);
    CHECK(LastWrite == 0xA0);
    CHECK(Stalls == 0);
    CHECK(Pm1aControl & SCI_EN);
    CHECK(BadAccesses == 0);

    /* Legacy mode, SCI_EN set some time after the request */
    Reset(0, 0xF1, 25);
    CHECK(HalpAcpiSwitchToAcpiMode(SMI_CMD, 0xF1, 0xF0, PM1A_CNT, FALSE));
    CHECK(Writes == 1);
    CHECK(LastWrite == 0xF1);
    CHECK(Stalls == 25);
    CHECK(BadAccesses == 0);

    /* Firmware that never sets SCI_EN: one request, then give up after three seconds */
    Reset(0, 0xA0, NEVER);
    CHECK(!HalpAcpiSwitchToAcpiMode(SMI_CMD, 0xA0, 0xA1, PM1A_CNT, FALSE));
    CHECK(Writes == 1);
    CHECK(StalledMicroseconds == 3000000);
    CHECK(BadAccesses == 0);

    /* No SMI_CMD: the firmware has no legacy mode */
    Reset(0, 0xA0, 0);
    CHECK(HalpAcpiSwitchToAcpiMode(0, 0xA0, 0xA1, PM1A_CNT, FALSE));
    CHECK(Writes == 0 && Reads == 0 && Stalls == 0);

    /* ACPI_ENABLE and ACPI_DISABLE both zero: no mode transition is supported */
    Reset(0, 0, 0);
    CHECK(HalpAcpiSwitchToAcpiMode(SMI_CMD, 0, 0, PM1A_CNT, FALSE));
    CHECK(Writes == 0 && Reads == 0 && Stalls == 0);

    /* Hardware-reduced ACPI has no legacy mode and no PM1 registers */
    Reset(0, 0xA0, 0);
    CHECK(HalpAcpiSwitchToAcpiMode(SMI_CMD, 0xA0, 0xA1, 0, TRUE));
    CHECK(Writes == 0 && Reads == 0 && Stalls == 0);

    /* A transition is supported but there is no PM1a control block to confirm it */
    Reset(0, 0xA0, 0);
    CHECK(!HalpAcpiSwitchToAcpiMode(SMI_CMD, 0xA0, 0xA1, 0, FALSE));
    CHECK(Writes == 0 && Reads == 0);

    /* SCI_EN is read without disturbing the other PM1 control bits */
    Reset(0x2C00, 0xA0, 0);
    CHECK(HalpAcpiSwitchToAcpiMode(SMI_CMD, 0xA0, 0xA1, PM1A_CNT, FALSE));
    CHECK(Pm1aControl == (0x2C00 | SCI_EN));

    /* An ACPI 1.0 FADT: PM1a_CNT_BLK gives the port */
    Reset(0, 0xA0, 0);
    MakeFadt(&Fadt, RTL_SIZEOF_THROUGH_FIELD(FADT, flags));
    SetXPm1aControl(&Fadt, 1, X_PM1A_CNT);
    CHECK(HalpAcpiEnterAcpiModeFromFadt(&Fadt));
    CHECK(Writes == 1 && LastWritePort == SMI_CMD && LastWrite == 0xA0);
    CHECK(Reads != 0);
    CHECK(BadAccesses == 0);

    /* A nonzero X_PM1a_CNT_BLK in system I/O space replaces PM1a_CNT_BLK (ACPI 6.5, 5.2.9) */
    Reset(0, 0xA0, 0);
    Pm1aPort = X_PM1A_CNT;
    MakeFadt(&Fadt, sizeof(Fadt));
    SetXPm1aControl(&Fadt, 1, X_PM1A_CNT);
    CHECK(HalpAcpiEnterAcpiModeFromFadt(&Fadt));
    CHECK(Writes == 1 && LastWritePort == SMI_CMD);
    CHECK(Reads != 0);
    CHECK(BadAccesses == 0);

    /* A zero X_PM1a_CNT_BLK leaves PM1a_CNT_BLK in use */
    Reset(0, 0xA0, 0);
    MakeFadt(&Fadt, sizeof(Fadt));
    SetXPm1aControl(&Fadt, 1, 0);
    CHECK(HalpAcpiEnterAcpiModeFromFadt(&Fadt));
    CHECK(Writes == 1);
    CHECK(BadAccesses == 0);

    /* X_PM1a_CNT_BLK in memory space: the HAL touches no port and leaves the switch to the ACPI driver */
    Reset(0, 0xA0, 0);
    MakeFadt(&Fadt, sizeof(Fadt));
    SetXPm1aControl(&Fadt, 0, 0xFED00000);
    CHECK(HalpAcpiEnterAcpiModeFromFadt(&Fadt));
    CHECK(Writes == 0 && Reads == 0 && Stalls == 0);

    /* HW_REDUCED_ACPI in the FADT flags */
    Reset(0, 0xA0, 0);
    MakeFadt(&Fadt, sizeof(Fadt));
    Fadt.flags = ACPI_HW_REDUCED_ACPI;
    CHECK(HalpAcpiEnterAcpiModeFromFadt(&Fadt));
    CHECK(Writes == 0 && Reads == 0 && Stalls == 0);

    /* The flags are not read past the end of a table that stops before them */
    Reset(0, 0xA0, 0);
    MakeFadt(&Fadt, RTL_SIZEOF_THROUGH_FIELD(FADT, gp1_blk_len));
    Fadt.flags = ACPI_HW_REDUCED_ACPI;
    CHECK(HalpAcpiEnterAcpiModeFromFadt(&Fadt));
    CHECK(Writes == 1);
    CHECK(BadAccesses == 0);

    /* A table too short to hold PM1a_CNT_BLK is left alone */
    Reset(0, 0xA0, 0);
    MakeFadt(&Fadt, RTL_SIZEOF_THROUGH_FIELD(FADT, pm1b_evt_blk_io_port));
    CHECK(HalpAcpiEnterAcpiModeFromFadt(&Fadt));
    CHECK(Writes == 0 && Reads == 0 && Stalls == 0);

    /* Firmware that never confirms the switch through the selected register */
    Reset(0, 0xA0, NEVER);
    Pm1aPort = X_PM1A_CNT;
    MakeFadt(&Fadt, sizeof(Fadt));
    SetXPm1aControl(&Fadt, 1, X_PM1A_CNT);
    CHECK(!HalpAcpiEnterAcpiModeFromFadt(&Fadt));
    CHECK(Writes == 1);
    CHECK(BadAccesses == 0);

    Reset(0, 0xA0, 0);
    MakeFadt(&Fadt, sizeof(Fadt));
    SetXPm1aControl(&Fadt, 1, 0x100000000LL | PM1A_CNT);
    CHECK(!HalpAcpiEnterAcpiModeFromFadt(&Fadt));
    CHECK(Writes == 0 && Reads == 0 && Stalls == 0);

    Reset(0, 0xA0, 0);
    MakeFadt(&Fadt, sizeof(Fadt));
    SetXPm1aControl(&Fadt, 1, 0x10000 | PM1A_CNT);
    CHECK(!HalpAcpiEnterAcpiModeFromFadt(&Fadt));
    CHECK(Writes == 0 && Reads == 0 && Stalls == 0);

    Reset(0, 0xA0, 0);
    MakeFadt(&Fadt, sizeof(Fadt));
    SetXPm1aControl(&Fadt, 1, 0xFFFF);
    CHECK(!HalpAcpiEnterAcpiModeFromFadt(&Fadt));
    CHECK(Writes == 0 && Reads == 0 && Stalls == 0);

    Reset(0, 0xA0, 0);
    Pm1aPort = 0xFFFE;
    MakeFadt(&Fadt, sizeof(Fadt));
    SetXPm1aControl(&Fadt, 1, 0xFFFE);
    CHECK(HalpAcpiEnterAcpiModeFromFadt(&Fadt));
    CHECK(Writes == 1 && Reads != 0);
    CHECK(BadAccesses == 0);

    Reset(0, 0xA0, 0);
    MakeFadt(&Fadt, sizeof(Fadt));
    SetXPm1aControl(&Fadt, 1, X_PM1A_CNT);
    Fadt.x_pm1a_ctrl_blk.BitOffset = 8;
    CHECK(!HalpAcpiEnterAcpiModeFromFadt(&Fadt));
    CHECK(Writes == 0 && Reads == 0 && Stalls == 0);

    Reset(0, 0xA0, 0);
    MakeFadt(&Fadt, RTL_SIZEOF_THROUGH_FIELD(FADT, flags));
    Fadt.pm1a_ctrl_blk_io_port = 0x10000 | PM1A_CNT;
    CHECK(!HalpAcpiEnterAcpiModeFromFadt(&Fadt));
    CHECK(Writes == 0 && Reads == 0 && Stalls == 0);

    Reset(0, 0xA0, 0);
    MakeFadt(&Fadt, RTL_SIZEOF_THROUGH_FIELD(FADT, flags));
    Fadt.smi_cmd_io_port = 0x10000 | SMI_CMD;
    CHECK(!HalpAcpiEnterAcpiModeFromFadt(&Fadt));
    CHECK(Writes == 0 && Reads == 0 && Stalls == 0);

    Reset(SCI_EN, 0xA0, 0);
    MakeFadt(&Fadt, RTL_SIZEOF_THROUGH_FIELD(FADT, flags));
    Fadt.smi_cmd_io_port = 0x10000 | SMI_CMD;
    CHECK(!HalpAcpiEnterAcpiModeFromFadt(&Fadt));
    CHECK(Writes == 0 && Reads == 0 && Stalls == 0);

    /* PM1_CNT_LEN must cover the word read of the PM1a control register (ACPI 6.5, 5.2.9) */
    Reset(0, 0xA0, 0);
    MakeFadt(&Fadt, sizeof(Fadt));
    Fadt.pm1_ctrl_len = 1;
    CHECK(!HalpAcpiEnterAcpiModeFromFadt(&Fadt));
    CHECK(Writes == 0 && Reads == 0 && Stalls == 0);

    Reset(0, 0xA0, 0);
    MakeFadt(&Fadt, sizeof(Fadt));
    Fadt.pm1_ctrl_len = 0;
    CHECK(!HalpAcpiEnterAcpiModeFromFadt(&Fadt));
    CHECK(Writes == 0 && Reads == 0 && Stalls == 0);

    Reset(0, 0xA0, 0);
    MakeFadt(&Fadt, sizeof(Fadt));
    SetXPm1aControl(&Fadt, 1, X_PM1A_CNT);
    Fadt.pm1_ctrl_len = 1;
    CHECK(!HalpAcpiEnterAcpiModeFromFadt(&Fadt));
    CHECK(Writes == 0 && Reads == 0 && Stalls == 0);

    Reset(0, 0xA0, 0);
    MakeFadt(&Fadt, RTL_SIZEOF_THROUGH_FIELD(FADT, pm1_evt_len));
    Fadt.pm1_ctrl_len = 2;
    CHECK(!HalpAcpiEnterAcpiModeFromFadt(&Fadt));
    CHECK(Writes == 0 && Reads == 0 && Stalls == 0);

    Reset(0, 0xA0, 0);
    MakeFadt(&Fadt, sizeof(Fadt));
    Fadt.pm1_ctrl_len = 4;
    CHECK(HalpAcpiEnterAcpiModeFromFadt(&Fadt));
    CHECK(Writes == 1 && Reads != 0);
    CHECK(BadAccesses == 0);

    printf("acpimode: %d checks, %d failures\n", Checks, Failures);
    return Failures ? 1 : 0;
}
