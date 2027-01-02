/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Verifies that KiArmCallOnStack of trap.S runs a routine on the given stack and comes back to the stack of its caller
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdint.h>

#define STACK_SIZE 0x3000

int Semihost(int Operation, const void *Argument);
static void Fail(const char *What);
void KiArmCallOnStack(void *Argument0, void *Argument1, void *Routine, void *StackTop);

static unsigned char StackArea[STACK_SIZE] __attribute__((aligned(16)));
static unsigned Calls;
static uintptr_t RoutineSp;
static void *Seen[2];
static int Arguments[2];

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

static void Routine(void *Argument0, void *Argument1)
{
    volatile unsigned Local = 0;

    Calls++;
    RoutineSp = (uintptr_t)&Local;
    Seen[0] = Argument0;
    Seen[1] = Argument1;
}

void HarnessMain(void)
{
    volatile unsigned Canary = 0x5AFE5AFE;
    uintptr_t Before = (uintptr_t)__builtin_frame_address(0);
    uintptr_t Top = (uintptr_t)(StackArea + sizeof(StackArea));

    KiArmCallOnStack(&Arguments[0], &Arguments[1], Routine, (void *)Top);

    if (Calls != 1)
        Fail("the routine was not called exactly once");
    if (Seen[0] != &Arguments[0] || Seen[1] != &Arguments[1])
        Fail("the routine got other arguments");
    if (RoutineSp >= Top || RoutineSp < Top - STACK_SIZE)
        Fail("the routine did not run on the given stack");
    if (Canary != 0x5AFE5AFE || (uintptr_t)__builtin_frame_address(0) != Before)
        Fail("the caller's stack was not restored");
    Exit(1);
}
