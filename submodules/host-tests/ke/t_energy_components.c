/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A session driver reports the state components of a process to the energy accounting
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/ps/energy.c"
#include <hostrt.h>

static EPROCESS SystemProcess;
static EPROCESS Process;
PEPROCESS PsInitialSystemProcess = &SystemProcess;

/* The 26100 window manager reports foreground, desktop visible, composition rendered, input and keyboard input */
static const ULONG StateComponents[] = { 4, 5, 6, 9, 13 };

int main(void)
{
    PPO_PROCESS_ENERGY_CONTEXT Context;
    ULONG i, Component;

    PsUpdateComponentPower(&Process, 1, 0x101);
    PsUpdateComponentPower(&Process, 2, 0x0000010200000103ULL);
    PsUpdateComponentPower(&Process, 3, 0x0000010400000105ULL);
    Context = Process.EnergyContext;
    HOST_CHECK(Context != NULL);
    if (Context == NULL)
        return HOST_CHECK_DONE();

    for (i = 0; i < RTL_NUMBER_OF(StateComponents); i++)
    {
        PsUpdateComponentPower(&Process, StateComponents[i], 1);
        PsUpdateComponentPower(&Process, StateComponents[i], 0);
    }
    for (Component = 4; Component < RTL_NUMBER_OF_FIELD(PROCESS_ENERGY_VALUES, Timelines); Component++)
        PsUpdateComponentPower(&Process, Component, 1);

    HOST_CHECK(Context->Values.DiskEnergy == 0x101);
    HOST_CHECK(Context->Values.NetworkTailEnergy == 0x102);
    HOST_CHECK(Context->Values.NetworkTxRxBytes == 0x103);
    HOST_CHECK(Context->Values.MbbTailEnergy == 0x104);
    HOST_CHECK(Context->Values.MbbTxRxBytes == 0x105);
    HOST_CHECK(Process.EnergyContext == Context);
    HOST_CHECK(SystemProcess.EnergyContext == NULL);
    return HOST_CHECK_DONE();
}
