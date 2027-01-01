/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Pin that the ARM HAL powers off and restarts through UEFI ResetSystem when the firmware has no PSCI
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/hal/armcommon/halarm64.c"
#include <setjmp.h>
#include <hostrt.h>

HALP_ARM64_PSCI_INFO HalpArm64PsciInfo;
const HAL_ARM64_SYSTEM_RESET *HalpArm64SystemReset;
static jmp_buf Halted;
static BOOLEAN InterruptsOff;
static char Calls[16];
static ULONG CallCount;

static VOID Record(char Call)
{
    if (CallCount < sizeof(Calls) - 1)
        Calls[CallCount++] = Call;
}

VOID _disable(VOID) { InterruptsOff = TRUE; }
VOID __wfi(VOID) { longjmp(Halted, 1); }
VOID NTAPI DbgBreakPoint(VOID) { Record('B'); }
LONG HalpPsciCallSmc(ULONGLONG FunctionId, ULONGLONG Arg0, ULONGLONG Arg1, ULONGLONG Arg2)
{
    HOST_CHECK(InterruptsOff);
    Record(FunctionId == PSCI_FN_SYSTEM_OFF ? 'O' : FunctionId == PSCI_FN_SYSTEM_RESET ? 'R' : '?');
    return PSCI_SUCCESS;
}
static VOID ExtensionRestart(VOID) { Record('X'); }
static const HAL_ARM64_SYSTEM_RESET Extension = { "test", ExtensionRestart };

VOID NTAPI HalpEfiResetSystem(_In_ ULONG ResetType)
{
    HOST_CHECK(InterruptsOff);
    Record(ResetType == HALP_EFI_RESET_SHUTDOWN ? 'S' : ResetType == HALP_EFI_RESET_COLD ? 'C' : '?');
}

static const char *Run(FIRMWARE_REENTRY Action, BOOLEAN Psci, const HAL_ARM64_SYSTEM_RESET *Reset)
{
    HalpArm64PsciInfo.Present = Psci;
    HalpArm64SystemReset = Reset;
    InterruptsOff = FALSE;
    CallCount = 0;
    if (!setjmp(Halted))
        HalReturnToFirmware(Action);
    Calls[CallCount] = '\0';
    return Calls;
}

#define CHECK_RUN(Action, Psci, Reset, Expected) \
    do { const char *Got = Run(Action, Psci, Reset); \
         HOST_CHECK_MSG(!strcmp(Got, Expected), "%s gave \"%s\", expected \"%s\"", #Action, Got, Expected); \
    } while (0)

int main(void)
{
    CHECK_RUN(HalHaltRoutine, TRUE, NULL, "");
    CHECK_RUN(HalHaltRoutine, FALSE, NULL, "");

    CHECK_RUN(HalPowerDownRoutine, TRUE, NULL, "O");
    CHECK_RUN(HalRestartRoutine, TRUE, &Extension, "R");
    CHECK_RUN(HalRebootRoutine, TRUE, NULL, "R");

    /* The Surface RT: FADT arm_boot_arch 0, no _S5, no reset register */
    CHECK_RUN(HalPowerDownRoutine, FALSE, NULL, "S");
    CHECK_RUN(HalPowerDownRoutine, FALSE, &Extension, "S");
    CHECK_RUN(HalRebootRoutine, FALSE, NULL, "C");
    CHECK_RUN(HalRestartRoutine, FALSE, NULL, "C");
    CHECK_RUN(HalRebootRoutine, FALSE, &Extension, "XC");
    CHECK_RUN(HalRestartRoutine, FALSE, &Extension, "XC");

    CHECK_RUN(HalInteractiveModeRoutine, FALSE, NULL, "B");

    return HOST_CHECK_DONE();
}
