/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Pin that the ARM HAL powers off and restarts through UEFI ResetSystem when the firmware has no PSCI
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <setjmp.h>
#include <stdio.h>
#include <string.h>
typedef unsigned char BOOLEAN;
typedef unsigned long ULONG;
typedef const char *PCSTR;
typedef void VOID;
#define NTAPI
#define _In_
#define TRUE 1
#define FALSE 0
#define CHECK(x) do { if (!(x)) { printf("FAIL line %d: %s\n", __LINE__, #x); Failures++; } } while (0)
#define DPRINT1(...) ((void)0)
#include "firmware_reset_types.h"
#include "firmware_reset_extension.h"

/* EFI_RESET_TYPE, UEFI 2.10 section 8.5.1 */
#define HALP_EFI_RESET_COLD 0
#define HALP_EFI_RESET_SHUTDOWN 2

static int Failures;
static jmp_buf Halted;
static BOOLEAN InterruptsOff;
static struct { BOOLEAN Present; } HalpArm64PsciInfo;
static const HAL_ARM64_SYSTEM_RESET *HalpArm64SystemReset;
static char Calls[16];
static ULONG CallCount;

static void Record(char Call)
{
    if (CallCount < sizeof(Calls) - 1)
        Calls[CallCount++] = Call;
}

static void _disable(void) { InterruptsOff = TRUE; }
static void DbgBreakPoint(void) { Record('B'); }
static void HalpPsciSystemOff(void) { Record('O'); }
static void HalpPsciSystemReset(void) { Record('R'); }
static void ExtensionRestart(void) { Record('X'); }
static const HAL_ARM64_SYSTEM_RESET Extension = { "test", ExtensionRestart };

static VOID NTAPI HalpEfiResetSystem(_In_ ULONG ResetType)
{
    CHECK(InterruptsOff);
    Record(ResetType == HALP_EFI_RESET_SHUTDOWN ? 'S' : ResetType == HALP_EFI_RESET_COLD ? 'C' : '?');
}

#define ARM64_DSB(x) ((void)0)
#define ARM64_ISB() ((void)0)
#define ARM64_WFI() longjmp(Halted, 1)

#include "firmware_reset_code.h"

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
         if (strcmp(Got, Expected)) { printf("FAIL line %d: %s gave \"%s\", expected \"%s\"\n", __LINE__, #Action, Got, Expected); Failures++; } \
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

    if (!Failures)
        printf("firmware reset: without PSCI the HAL powers off and restarts through UEFI ResetSystem\n");
    return Failures != 0;
}
