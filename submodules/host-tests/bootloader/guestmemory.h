/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Memory at the physical addresses the 32-bit loader keeps in a ULONG; include it before the loader's source
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <blefi.h>
#include <sys/mman.h>

#ifndef __APPLE__
#define GUEST_OFFSET 0ULL
#else
/* macOS keeps the low 4 GB unmapped: the memory sits GUEST_OFFSET above its address, and a load or store of the loader
 * at the address itself faults and is repeated there. */
#include <signal.h>
#include <ucontext.h>
#define GUEST_OFFSET 0x7000000000ULL
#endif

static struct { ULONG64 Base, End; } GuestRanges[4];

/* Where the test itself finds the memory at a physical address */
static PVOID GuestPointer(ULONG64 Address)
{
    return (PVOID)(ULONG_PTR)(Address + GUEST_OFFSET);
}

static PVOID GuestTranslate(const void *Pointer)
{
    ULONG Range;

    for (Range = 0; Range < ARRAYSIZE(GuestRanges); Range++)
    {
        if ((ULONG_PTR)Pointer >= GuestRanges[Range].Base && (ULONG_PTR)Pointer < GuestRanges[Range].End)
            return GuestPointer((ULONG_PTR)Pointer);
    }
    return (PVOID)Pointer;
}

#ifdef __APPLE__
static void GuestFault(int Signal, siginfo_t *Info, void *Context)
{
    ucontext_t *Machine = Context;
    PULONG64 Registers = (PULONG64)Machine->uc_mcontext->__ss.__x;
    /* Every load and store has its base register in bits 5 to 9 */
    ULONG Base = (*(PULONG)Machine->uc_mcontext->__ss.__pc >> 5) & 31;

    if (Base >= 29 || GuestTranslate(Info->si_addr) == Info->si_addr)
        signal(Signal, SIG_DFL);
    else
        Registers[Base] += GUEST_OFFSET;
}
#endif

static void GuestInitialize(void)
{
#ifdef __APPLE__
    struct sigaction Action = { 0 };

    Action.sa_sigaction = GuestFault;
    Action.sa_flags = SA_SIGINFO;
    sigaction(SIGSEGV, &Action, NULL);
    sigaction(SIGBUS, &Action, NULL);
#endif
}

static void GuestMap(ULONG Base, ULONG Bytes)
{
    PVOID Memory = mmap(GuestPointer(Base), Bytes, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
    ULONG Range = 0;

    if (Memory != GuestPointer(Base))
    {
        printf("no guest memory at 0x%08X\n", Base);
        exit(2);
    }
    while (GuestRanges[Range].End)
        Range++;
    GuestRanges[Range].Base = Base;
    GuestRanges[Range].End = (ULONG64)Base + Bytes;
}

static void *GuestCopy(void *To, const void *From, size_t Size) { memcpy(GuestTranslate(To), GuestTranslate(From), Size); return To; }
static void *GuestSet(void *To, int Byte, size_t Size) { memset(GuestTranslate(To), Byte, Size); return To; }
static int GuestCompare(const void *One, const void *Two, size_t Size) { return memcmp(GuestTranslate(One), GuestTranslate(Two), Size); }
#undef memcpy
#undef memset
#undef memcmp
#define memcpy GuestCopy
#define memset GuestSet
#define memcmp GuestCompare
