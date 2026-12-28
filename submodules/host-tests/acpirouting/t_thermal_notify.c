/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later
 * PURPOSE:     Thermal notifications wake readers without flooding the kernel log
 */

#include <stdint.h>
#include <stdio.h>

typedef void VOID, *PVOID;
typedef uint32_t ULONG;
typedef struct
{
    volatile int32_t ThermalStamp;
    unsigned Queries;
} PDO_DEVICE_DATA, *PPDO_DEVICE_DATA;

static unsigned Messages;

#define NTAPI
#define InterlockedIncrement(Stamp) (++*(Stamp))
#define DPRINT1(...) ((void)++Messages)

static void AcpiThermalQueueQueryWork(PPDO_DEVICE_DATA Zone)
{
    Zone->Queries++;
}

#include "thermal_notify.h"

int main(void)
{
    PDO_DEVICE_DATA Zone = { 1, 0 };
    unsigned i;

    AcpiThermalNotify(NULL, 0x80);
    AcpiThermalNotify(&Zone, 0x83);
    if (Zone.ThermalStamp != 1 || Zone.Queries)
        return 1;

    for (i = 0; i < 128; i++)
    {
        AcpiThermalNotify(&Zone, 0x80);
        if (Zone.ThermalStamp != (int32_t)i + 2 || Zone.Queries != i + 1)
            return 1;
    }
    AcpiThermalNotify(&Zone, 0x81);
    AcpiThermalNotify(&Zone, 0x82);
    printf("%u queries, %u unconditional messages\n", Zone.Queries, Messages);
    return Zone.ThermalStamp != 131 || Zone.Queries != 130 || Messages != 0;
}
