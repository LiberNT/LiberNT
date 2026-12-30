/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     ARM32 in-tree __chkstk stays inside a frame that ends just above a guard section
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdint.h>

#define GUARD_SECTION 0x47E00000u
#define FRAME_BYTES 0x1550u

int Semihost(int Operation, const void *Argument);
uint32_t ProbeOn(uintptr_t Sp, uint32_t Bytes, uintptr_t *SpAfter);

static uint32_t L1[4096] __attribute__((aligned(16384)));

static void __attribute__((noreturn)) Exit(int Pass, const char *What)
{
    Semihost(0x04, What);
    Semihost(0x04, Pass ? "\nPASS\n" : "\nFAIL\n");
    Semihost(0x18, (const void *)(Pass ? 0x20026 : 0x20023));
    for (;;) { }
}

void OnDataAbort(uint32_t Address)
{
    Exit(0, Address >= GUARD_SECTION && Address < GUARD_SECTION + 0x100000u ?
            "__chkstk read the guard section below a frame that fits above it" :
            "__chkstk took a data abort outside the guard section");
}

void HarnessMain(void)
{
    uintptr_t Sp = GUARD_SECTION + 0x100000u + 0x1600u;
    uintptr_t SpAfter = 0;
    uint32_t Bytes, i, Sctlr;

    for (i = 0; i < 4096; i++)
        L1[i] = 0;
    for (i = 0x400; i < 0x480; i++)
        if ((i << 20) != GUARD_SECTION)
            L1[i] = (i << 20) | (1u << 12) | (1u << 3) | (1u << 2) | (3u << 10) | 2u;

    __asm__ volatile("mcr p15, 0, %0, c2, c0, 2" :: "r"(0));
    __asm__ volatile("mcr p15, 0, %0, c2, c0, 0" :: "r"(L1));
    __asm__ volatile("mcr p15, 0, %0, c3, c0, 0" :: "r"(0x55555555));
    __asm__ volatile("mcr p15, 0, %0, c8, c7, 0" :: "r"(0));
    __asm__ volatile("mrc p15, 0, %0, c1, c0, 0" : "=r"(Sctlr));
    Sctlr |= 1u;
    Sctlr &= ~((1u << 30) | (1u << 13));
    __asm__ volatile("dsb\n\tmcr p15, 0, %0, c1, c0, 0\n\tisb" :: "r"(Sctlr) : "memory");

    Bytes = ProbeOn(Sp, FRAME_BYTES, &SpAfter);
    if (Bytes != FRAME_BYTES)
        Exit(0, "__chkstk did not return the frame size in bytes in r4");
    if (SpAfter != Sp)
        Exit(0, "__chkstk moved sp");
    Exit(1, "__chkstk probed a 0x1550-byte frame that ends 0xB0 bytes above the guard section");
}
