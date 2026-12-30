/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The AMD64 HAL's legacy affinity-mask calls reach the processor-set routines with group 0 and the mask
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "hal/halx86/smp/ipi.c"
#include <hostrt.h>

static const KAFFINITY Mask = (KAFFINITY)1 << 47;
static ULONG Calls;

VOID HalpRequestIpi(ULONG Group, KAFFINITY TargetSet)
{
    HOST_CHECK(Group == 0 && TargetSet == Mask);
    Calls++;
}

VOID HalpSendNMI(ULONG Group, KAFFINITY TargetSet)
{
    HOST_CHECK(Group == 0 && TargetSet == Mask);
    Calls++;
}

VOID HalpSendSoftwareInterrupt(ULONG Group, KAFFINITY TargetSet, KIRQL Irql)
{
    HOST_CHECK(Group == 0 && TargetSet == Mask && Irql == DISPATCH_LEVEL);
    Calls++;
}

int main(void)
{
    HalRequestIpi(Mask);
    HalSendNMI(Mask);
    HalSendSoftwareInterrupt(Mask, DISPATCH_LEVEL);
    HOST_CHECK(Calls == 3);
    return HOST_CHECK_DONE();
}
