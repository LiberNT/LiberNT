/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Pin the UEFI ResetSystem call of the HAL, after another runtime service faulted included
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "hal/arch/common/generic/efi.c"
#include <hostrt.h>

/* EFI_RESET_TYPE, UEFI 2.10 section 8.5.1 */
_Static_assert(HALP_EFI_RESET_COLD == 0, "EfiResetCold");
_Static_assert(HALP_EFI_RESET_SHUTDOWN == 2, "EfiResetShutdown");

static ULONG_PTR Seen[HALP_EFI_ARGUMENTS];
static PVOID SeenService;
static ULONG Calls;
static BOOLEAN Faults;

BOOLEAN NTAPI HalpArchCallEfiRuntime(PVOID Service, const ULONG_PTR *Arguments, PULONG_PTR Status)
{
    ULONG Index;

    Calls++;
    SeenService = Service;
    for (Index = 0; Index < HALP_EFI_ARGUMENTS; Index++)
        Seen[Index] = Arguments[Index];
    if (Faults)
        return FALSE;
    *Status = HALP_EFI_UNSUPPORTED;
    return TRUE;
}

static ULONG_PTR ResetService;
static ULONG_PTR OtherService;

int main(void)
{
    ULONG_PTR Status;

    HalpEfiResetSystem(HALP_EFI_RESET_SHUTDOWN);
    HOST_CHECK(Calls == 0);

    HalpEfiRuntimeServices.ResetSystem = (ULONG_PTR)&ResetService;
    HalpEfiResetSystem(HALP_EFI_RESET_SHUTDOWN);
    HOST_CHECK(Calls == 1);
    HOST_CHECK(SeenService == &ResetService);
    HOST_CHECK(Seen[0] == HALP_EFI_RESET_SHUTDOWN);
    HOST_CHECK(Seen[1] == HALP_EFI_SUCCESS);
    HOST_CHECK(Seen[2] == 0);
    HOST_CHECK(Seen[3] == 0);

    HalpEfiResetSystem(HALP_EFI_RESET_COLD);
    HOST_CHECK(Calls == 2);
    HOST_CHECK(Seen[0] == HALP_EFI_RESET_COLD);
    HOST_CHECK(Seen[1] == HALP_EFI_SUCCESS);

    /* The Surface RT GetTime aborts on the RTC's physical address and turns the other runtime services off */
    Faults = TRUE;
    HOST_CHECK(!HalpEfiCall(&OtherService, Seen, &Status));
    HOST_CHECK(Calls == 3);
    HOST_CHECK(HalpEfiRuntimeFaulted == 1);
    HOST_CHECK(!HalpEfiCall(&OtherService, Seen, &Status));
    HOST_CHECK(Calls == 3);

    HalpEfiResetSystem(HALP_EFI_RESET_SHUTDOWN);
    HOST_CHECK(Calls == 4);
    HOST_CHECK(SeenService == &ResetService);
    HOST_CHECK(Seen[0] == HALP_EFI_RESET_SHUTDOWN);
    HOST_CHECK(HalpEfiRuntimeFaulted == 1);

    return HOST_CHECK_DONE();
}
