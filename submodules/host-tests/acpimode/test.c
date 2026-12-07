/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests that the HAL moves legacy-mode firmware to ACPI mode and leaves ACPI-mode firmware alone
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#include <stdio.h>

BOOLEAN NTAPI HalpAcpiSwitchToAcpiMode(ULONG SmiCommandPort, UCHAR AcpiEnableValue, UCHAR AcpiDisableValue,
                                       ULONG Pm1aControlPort, BOOLEAN HardwareReduced);

#define SMI_CMD     0xB2
#define PM1A_CNT    0x404
#define SCI_EN      0x0001
#define NEVER       0xFFFFFFFFu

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

#define CHECK(condition) \
    do { \
        if (!(condition)) { \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition); \
            Failures++; \
        } \
    } while (0)

USHORT
READ_PORT_USHORT(PUSHORT Port)
{
    Reads++;
    if ((ULONG_PTR)Port != PM1A_CNT)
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
}

int
main(void)
{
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

    if (Failures)
        return 1;
    printf("acpimode: all checks passed\n");
    return 0;
}
