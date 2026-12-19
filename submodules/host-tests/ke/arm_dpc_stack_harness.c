/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Verifies that ARMv7 retires deferred procedure calls on the processor DPC stack
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdint.h>
#include <stddef.h>

typedef void VOID, *PVOID;
typedef uint32_t ULONG;
typedef uintptr_t ULONG_PTR;
typedef struct _KPRCB { ULONG Number; PVOID DpcStack; } KPRCB, *PKPRCB;
#define NTAPI
#define _In_
#define _In_opt_
#define KERNEL_STACK_SIZE 0x3000
#define UNREFERENCED_PARAMETER(P) ((void)(P))
#define ASSERT(e) do { if (!(e)) Fail("assertion " #e); } while (0)

int Semihost(int Operation, const void *Argument);
static void Fail(const char *What);
VOID NTAPI KiArmCallOnStack(PVOID Argument0, PVOID Argument1, PVOID Routine, PVOID StackTop);
VOID NTAPI KiRetireDpcList(PKPRCB Prcb);

static unsigned char DpcStackArea[KERNEL_STACK_SIZE] __attribute__((aligned(16)));
static KPRCB Prcb;
static ULONG Calls;
static ULONG_PTR DpcSp;
static PKPRCB DpcPrcb;

static void __attribute__((noreturn)) Exit(int Pass)
{
    Semihost(0x04, Pass ? "PASS\n" : "FAIL\n");
    Semihost(0x18, (const void *)(Pass ? 0x20026 : 0x20023));
    for (;;) { }
}

static void Fail(const char *What)
{
    Semihost(0x04, What);
    Semihost(0x04, "\n");
    Exit(0);
}

VOID NTAPI KiRetireDpcList(PKPRCB Current)
{
    volatile ULONG Local = 0;

    Calls++;
    DpcSp = (ULONG_PTR)&Local;
    DpcPrcb = Current;
}

#include "arm_dpc_retire.h"


void HarnessMain(void)
{
    volatile ULONG Canary = 0x5AFE5AFE;
    ULONG_PTR Before = (ULONG_PTR)__builtin_frame_address(0);
    ULONG_PTR Top = (ULONG_PTR)(DpcStackArea + sizeof(DpcStackArea));

    Prcb.DpcStack = (PVOID)Top;
    KiRetireDpcListInDpcStack(&Prcb, Prcb.DpcStack);

    if (Calls != 1)
        Fail("KiRetireDpcList was not called exactly once");
    if (DpcPrcb != &Prcb)
        Fail("KiRetireDpcList got another PRCB");
    if (DpcSp >= Top || DpcSp < Top - KERNEL_STACK_SIZE)
        Fail("KiRetireDpcList did not run on the DPC stack");
    if (Canary != 0x5AFE5AFE || (ULONG_PTR)__builtin_frame_address(0) != Before)
        Fail("the caller's stack was not restored");
    Exit(1);
}
