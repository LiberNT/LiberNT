/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Check LoongArch firmware reset selection and the idle fallback
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <setjmp.h>
#include <stdio.h>
#include <stdint.h>
#include "firmware_reset_types.h"
#include "efi_reset_defines.h"

typedef void VOID;
#define NTAPI
#define _In_
#define UNREFERENCED_PARAMETER(x) ((void)(x))
static jmp_buf Halt;
static int Disabled, Calls, Type, Failures;

static void HalpEfiResetSystem(uint32_t ResetType)
{
    if (!Disabled)
        Failures++;
    Calls++;
    Type = ResetType;
}

#define _disable() (Disabled = 1)
#define __asm__
#define __volatile__(instruction) longjmp(Halt, 1)
#include "loongarch_reset.h"
#undef __volatile__
#undef __asm__

static void Check(FIRMWARE_REENTRY Action, int Expected)
{
    Disabled = Calls = 0;
    Type = -1;
    if (!setjmp(Halt))
    {
        HalReturnToFirmware(Action);
        Failures++;
    }
    if (!Disabled || Calls != (Expected >= 0) || Type != Expected)
    {
        printf("action %u: disabled=%d calls=%d type=%d expected=%d\n", (unsigned)Action, Disabled, Calls, Type, Expected);
        Failures++;
    }
}

int main(void)
{
    Check(HalHaltRoutine, -1);
    Check(HalPowerDownRoutine, 2);
    Check(HalRestartRoutine, 0);
    Check(HalRebootRoutine, 0);
    Check(HalInteractiveModeRoutine, -1);
    Check(HalMaximumRoutine, -1);
    return Failures != 0;
}
