/*
 * PROJECT:     LiberNT
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     A bus DMA callback must terminate at the adapter factory
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdio.h>
#include <stdlib.h>

#define NTAPI
#define ASSERT(x) do { if (!(x)) abort(); } while (0)
#define UNREFERENCED_PARAMETER(x) ((void)(x))
typedef void *PVOID, *PDMA_ADAPTER, *PDEVICE_DESCRIPTION;
typedef unsigned long *PULONG;
typedef struct { PVOID Self; } BUS_DEVICE, *PBUS_DEVICE;

static BUS_DEVICE Bus = { &Bus };
static int Calls, Failure, Description, Adapter;
static PDMA_ADAPTER NTAPI LbpDma(PVOID, PDEVICE_DESCRIPTION, PULONG);

/* The ARM64 HAL asks the supplied PDO for its BUS_INTERFACE_STANDARD. */
static PDMA_ADAPTER
Request(PVOID Object, PDEVICE_DESCRIPTION Desc, PULONG Registers)
{
    if (++Calls > 1)
    {
        fprintf(stderr, "DMA factory re-entered the PDO callback\n");
        exit(1);
    }
    ASSERT(Desc == &Description);
    if (Object)
    {
        ASSERT(Object == Bus.Self);
        return LbpDma(&Bus, Desc, Registers);
    }
    if (Failure)
        return NULL;
    *Registers = 16;
    return &Adapter;
}

#define IoGetDmaAdapter Request
#define HalGetDmaAdapter Request
#include "bus_dma.h"

int main(void)
{
    unsigned long Registers = 0;
    ASSERT(LbpDma(&Bus, &Description, &Registers) == &Adapter);
    ASSERT(Calls == 1 && Registers == 16);
    Calls = 0;
    Failure = 1;
    ASSERT(LbpDma(&Bus, &Description, &Registers) == NULL);
    ASSERT(Calls == 1);
    puts("DMA factory success and failure reached once each");
    return 0;
}
