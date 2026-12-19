/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The SD bus driver powers the bus before it enables the SD clock, which a controller that drops the enable without power needs
 * COPYRIGHT:   Copyright 2026 LiberNT
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define VOID void
#define _In_
#define _Out_
#define _Inout_
#define FALSE 0
#define TRUE 1
#define KernelMode 0
#define DPRINT1(...) do { } while (0)
#define NT_SUCCESS(s) ((NTSTATUS)(s) >= 0)
#define STATUS_SUCCESS ((NTSTATUS)0)
#define STATUS_IO_TIMEOUT ((NTSTATUS)0xC00000B5)
typedef unsigned char UCHAR;
typedef unsigned short USHORT;
typedef unsigned int ULONG;
typedef long LONG;
typedef int NTSTATUS;
typedef unsigned long long ULONGLONG;
typedef long long LONGLONG;
typedef int BOOLEAN;
typedef union { struct { ULONG LowPart; LONG HighPart; }; LONGLONG QuadPart; } LARGE_INTEGER;
typedef struct { ULONG MaxClockFrequency; volatile LONG CurrentClockKhz; } FDO_EXTENSION, *PFDO_EXTENSION;

#include <libernt/drivers/sd/sdhci.h>
#include <libernt/drivers/sd/sddef.h>

/* The controller ignores the SD clock enable while the bus has no power and reports the internal clock stable once it runs */
static UCHAR PowerRegister;
static USHORT ClockRegister;
static ULONGLONG Now;
static ULONG Events, PowerWrittenAt, ClockWrittenAt;
static int StableNever;

static void SdBusWriteReg8(PFDO_EXTENSION Fdo, ULONG Register, UCHAR Value)
{
    (void)Fdo;
    if (Register == SDHCI_POWER_CONTROL)
    {
        PowerRegister = Value;
        PowerWrittenAt = ++Events;
    }
}

static void SdBusWriteReg16(PFDO_EXTENSION Fdo, USHORT Register, USHORT Value)
{
    (void)Fdo;
    if (Register == SDHCI_CLOCK_CONTROL)
    {
        if (!(PowerRegister & SDHCI_PC_BUS_POWER_ON))
            Value &= (USHORT)~SDHCI_CLK_SD_CLK_ENABLE;
        ClockRegister = Value;
        if (!ClockWrittenAt)
            ClockWrittenAt = ++Events;
    }
}

static USHORT SdBusReadReg16(PFDO_EXTENSION Fdo, USHORT Register)
{
    USHORT Value = ClockRegister;

    (void)Fdo;
    if (Register != SDHCI_CLOCK_CONTROL)
        return 0;
    if ((Value & SDHCI_CLK_INT_CLK_ENABLE) && !StableNever)
        Value |= SDHCI_CLK_INT_CLK_STABLE;
    return Value;
}

static void KeDelayExecutionThread(int Mode, BOOLEAN Alertable, LARGE_INTEGER *Interval)
{
    (void)Mode;
    (void)Alertable;
    Now += (ULONGLONG)(-Interval->QuadPart);
}

static ULONGLONG KeQueryInterruptTime(void) { return Now; }
static LONG InterlockedExchange(volatile LONG *Target, LONG Value) { LONG Old = *Target; *Target = Value; return Old; }

#include "sdbus_power_clock_code.h"

static ULONG Checks, Failures;
#define CHECK(Condition) do { Checks++; if (!(Condition)) { Failures++; printf("FAIL line %d: %s\n", __LINE__, #Condition); } } while (0)

static void Reset(void)
{
    PowerRegister = 0;
    ClockRegister = 0;
    Now = 0;
    Events = PowerWrittenAt = ClockWrittenAt = 0;
    StableNever = 0;
}

int main(void)
{
    FDO_EXTENSION Fdo;
    NTSTATUS Status;

    /* A host with 3.3 V and a 100 MHz base clock: the clock enable has to stick */
    Reset();
    memset(&Fdo, 0, sizeof(Fdo));
    Fdo.MaxClockFrequency = 100000;
    Status = SdBusPowerUpBus(&Fdo, SDHCI_CAP_VOLTAGE_330);
    CHECK(NT_SUCCESS(Status));
    CHECK(PowerRegister == (SDHCI_PC_BUS_VOLTAGE_330 | SDHCI_PC_BUS_POWER_ON));
    CHECK(PowerWrittenAt && ClockWrittenAt && PowerWrittenAt < ClockWrittenAt);
    CHECK(ClockRegister & SDHCI_CLK_SD_CLK_ENABLE);
    CHECK(ClockRegister & SDHCI_CLK_INT_CLK_ENABLE);
    CHECK(Fdo.CurrentClockKhz != 0 && Fdo.CurrentClockKhz <= SD_INIT_CLOCK_KHZ);

    /* No supported voltage: no clock without power */
    Reset();
    memset(&Fdo, 0, sizeof(Fdo));
    Fdo.MaxClockFrequency = 100000;
    Status = SdBusPowerUpBus(&Fdo, 0);
    CHECK(Status == STATUS_SD_BUS_POWER_ERROR);
    CHECK(!PowerRegister && !ClockWrittenAt && !Fdo.CurrentClockKhz);

    /* An internal clock that never settles times out and leaves the SD clock off */
    Reset();
    memset(&Fdo, 0, sizeof(Fdo));
    Fdo.MaxClockFrequency = 100000;
    StableNever = 1;
    Status = SdBusPowerUpBus(&Fdo, SDHCI_CAP_VOLTAGE_180);
    CHECK(Status == STATUS_IO_TIMEOUT);
    CHECK(!(ClockRegister & SDHCI_CLK_SD_CLK_ENABLE) && !Fdo.CurrentClockKhz);

    printf("sdbus.power_clock_order: %u checks / %u failures\n", Checks, Failures);
    return Failures ? 1 : 0;
}
