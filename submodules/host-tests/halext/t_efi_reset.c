/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Pin the UEFI ResetSystem call of the HAL, after another runtime service faulted included
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdio.h>
#include <stdint.h>
typedef unsigned char BOOLEAN;
typedef unsigned long ULONG;
typedef uintptr_t ULONG_PTR, *PULONG_PTR;
typedef long LONG;
typedef void *PVOID;
typedef void VOID;
typedef struct { int Unused; } KGUARDED_MUTEX, KSPIN_LOCK;
#define NTAPI
#define _In_
#define _In_reads_(n)
#define _Out_
#define TRUE 1
#define FALSE 0
#define CHECK(x) do { if (!(x)) { printf("FAIL line %d: %s\n", __LINE__, #x); Failures++; } } while (0)
#define ASSERT(x) CHECK(x)
#define DPRINT1(...) ((void)0)
#define ReadAcquire(p) (*(volatile LONG *)(p))
#define InterlockedExchange(p, v) __atomic_exchange_n((p), (v), __ATOMIC_SEQ_CST)

static int Failures;
#include "efi_reset_types.h"
#include "efi_reset_defines.h"

/* EFI_RESET_TYPE, UEFI 2.10 section 8.5.1 */
_Static_assert(HALP_EFI_RESET_COLD == 0, "EfiResetCold");
_Static_assert(HALP_EFI_RESET_SHUTDOWN == 2, "EfiResetShutdown");

static ULONG_PTR Seen[HALP_EFI_ARGUMENTS];
static PVOID SeenService;
static ULONG Calls;
static BOOLEAN Faults;

static BOOLEAN NTAPI HalpArchCallEfiRuntime(PVOID Service, const ULONG_PTR *Arguments, PULONG_PTR Status);

#include "efi_reset_code.h"

static BOOLEAN NTAPI HalpArchCallEfiRuntime(PVOID Service, const ULONG_PTR *Arguments, PULONG_PTR Status)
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
    CHECK(Calls == 0);

    HalpEfiRuntimeServices.ResetSystem = (ULONG_PTR)&ResetService;
    HalpEfiResetSystem(HALP_EFI_RESET_SHUTDOWN);
    CHECK(Calls == 1);
    CHECK(SeenService == &ResetService);
    CHECK(Seen[0] == HALP_EFI_RESET_SHUTDOWN);
    CHECK(Seen[1] == HALP_EFI_SUCCESS);
    CHECK(Seen[2] == 0);
    CHECK(Seen[3] == 0);

    HalpEfiResetSystem(HALP_EFI_RESET_COLD);
    CHECK(Calls == 2);
    CHECK(Seen[0] == HALP_EFI_RESET_COLD);
    CHECK(Seen[1] == HALP_EFI_SUCCESS);

    /* The Surface RT GetTime aborts on the RTC's physical address and turns the other runtime services off */
    Faults = TRUE;
    CHECK(!HalpEfiCall(&OtherService, Seen, &Status));
    CHECK(Calls == 3);
    CHECK(HalpEfiRuntimeFaulted == 1);
    CHECK(!HalpEfiCall(&OtherService, Seen, &Status));
    CHECK(Calls == 3);

    HalpEfiResetSystem(HALP_EFI_RESET_SHUTDOWN);
    CHECK(Calls == 4);
    CHECK(SeenService == &ResetService);
    CHECK(Seen[0] == HALP_EFI_RESET_SHUTDOWN);
    CHECK(HalpEfiRuntimeFaulted == 1);

    if (!Failures)
        printf("efi reset: ResetSystem gets the reset type and EFI_SUCCESS, even once runtime services faulted\n");
    return Failures != 0;
}
