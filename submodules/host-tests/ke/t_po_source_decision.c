/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The power source told last is the one the batteries report, whichever thread decided it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define INITGUID
#include <ntoskrnl.h>
#include <hostrt.h>
#include "ntos/po/powersrc.c"

static POP_SOURCE_BATTERY First, Second;
static ULONG Told = PoAc, Tells;
static BOOLEAN PlugIn;

/* Between the decision for battery power and telling it, the charger of the other battery is plugged in */
VOID NTAPI PopSetPowerSource(SYSTEM_POWER_CONDITION Source)
{
    if (PlugIn)
    {
        PlugIn = FALSE;
        HOST_CHECK(Source == PoDc);
        Second.PowerState = BATTERY_POWER_ON_LINE;
        PopSourceDecide();
        HOST_CHECK(Tells == 3 && Told == PoAc);
    }
    Told = Source;
    Tells++;
}

NTSTATUS NTAPI PopSetPowerSettingValue(LPCGUID Setting, SYSTEM_POWER_CONDITION Condition, PVOID Value, ULONG Length)
{
    if (IsEqualGUID(Setting, &GUID_ACDC_POWER_SOURCE))
        PopSetPowerSource(*(PULONG)Value);
    return STATUS_SUCCESS;
}

int main(void)
{
    InitializeListHead(&PopSourceBatteries);
    KeInitializeGuardedMutex(&PopSourceLock);
    First.Known = Second.Known = TRUE;
    First.PowerState = Second.PowerState = BATTERY_POWER_ON_LINE;
    InsertTailList(&PopSourceBatteries, &First.Link);
    InsertTailList(&PopSourceBatteries, &Second.Link);

    PopSourceDecide();
    HOST_CHECK(Tells == 0);
    First.PowerState = 0;
    PopSourceDecide();
    HOST_CHECK(Tells == 0);
    Second.PowerState = 0;
    PopSourceDecide();
    HOST_CHECK(Tells == 1 && Told == PoDc);
    Second.PowerState = BATTERY_POWER_ON_LINE;
    PopSourceDecide();
    HOST_CHECK(Tells == 2 && Told == PoAc);

    Second.PowerState = 0;
    PlugIn = TRUE;
    PopSourceDecide();
    HOST_CHECK(!PlugIn);
    HOST_CHECK_MSG(PopSourceCurrent == PoAc && Told == PoAc, "source %u was told last, the machine runs on %u", (unsigned)Told, (unsigned)PopSourceCurrent);
    return HOST_CHECK_DONE();
}
