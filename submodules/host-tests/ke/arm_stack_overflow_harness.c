/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Verifies that an ARMv7 kernel stack overflow bugchecks instead of looping in the abort entry
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdint.h>

#define GUARD_SECTION 0x47E00000u
#define STACK_SECTION 0x47F00000u
#define UART 0x09000000u

extern char KiArmVectorTable[];
extern void FaultingLoadPc(void);
int Semihost(int Operation, const void *Argument);
void RunOnStack(uintptr_t Sp) __attribute__((noreturn));
void FaultingLoad(uintptr_t Address) __attribute__((noreturn));

static uint32_t L1[4096] __attribute__((aligned(16384)));
static unsigned char Pcr[0x2000] __attribute__((aligned(4096)));
static unsigned char Prcb[0x1000] __attribute__((aligned(16)));
static unsigned char PanicStack[0x1000] __attribute__((aligned(16)));
static uintptr_t OverflowSp;

static void Print(const char *Text)
{
    Semihost(0x04, Text);
}

static void Hex(const char *Name, uint32_t Value)
{
    static const char Digits[] = "0123456789abcdef";
    char Text[48];
    int i = 0, Shift;

    while (Name[i] && i < 32) { Text[i] = Name[i]; i++; }
    Text[i++] = ' ';
    for (Shift = 28; Shift >= 0; Shift -= 4) Text[i++] = Digits[(Value >> Shift) & 0xF];
    Text[i++] = '\n';
    Text[i] = 0;
    Print(Text);
}

static void __attribute__((noreturn)) Exit(int Pass)
{
    Print(Pass ? "PASS\n" : "FAIL\n");
    if (Pass)
        Semihost(0x18, (const void *)0x20026);
    Semihost(0x18, (const void *)0x20023);
    for (;;) { }
}

void KeBugCheckEx(uint32_t Code, uint32_t P1, uint32_t P2, uint32_t P3, uint32_t P4)
{
    uintptr_t Sp = (uintptr_t)__builtin_frame_address(0);
    int Pass = 1;

    Hex("bugcheck", Code);
    Hex("p1", P1);
    Hex("p2", P2);
    Hex("p3", P3);
    Hex("p4", P4);
#if SCENARIO == 1
    Pass &= Code == 0x7F;
    Pass &= P1 == 8;
    Pass &= P2 <= OverflowSp && P2 >= GUARD_SECTION + 0x100000u - 0x40;
    Pass &= P3 >= GUARD_SECTION && P3 < GUARD_SECTION + 0x100000u;
    Pass &= (P4 & 0x40F) == 0x5;
    Pass &= Sp > (uintptr_t)PanicStack && Sp <= (uintptr_t)PanicStack + sizeof(PanicStack);
#else
    Pass = 0;
#endif
    Exit(Pass);
}

typedef struct { uint32_t FaultStatus, FaultAddress; } FAKE_TF;

void KiArmTrapDispatch(unsigned char *TrapFrame, uint32_t Vector)
{
    uint32_t Pc = *(uint32_t *)(TrapFrame + 0x80);
    uint32_t Cpsr = *(uint32_t *)(TrapFrame + 0x84);
    int Pass = 1;

    Hex("dispatch", Vector);
    Hex("pc", Pc);
    Hex("cpsr", Cpsr);
#if SCENARIO == 2
    Pass &= Vector == 4;
    Pass &= (Pc & ~1u) == ((uintptr_t)FaultingLoadPc & ~1u);
    Pass &= (Cpsr & 0x1F) == 0x13;
#else
    Pass = 0;
#endif
    Exit(Pass);
}

void HarnessMain(void)
{
    uint32_t i, Sctlr;

    for (i = 0; i < 4096; i++)
        L1[i] = 0;
    L1[UART >> 20] = UART | (1u << 2) | (3u << 10) | 2u;
    for (i = 0x400; i < 0x480; i++)
        if ((i << 20) != GUARD_SECTION)
            L1[i] = (i << 20) | (1u << 12) | (1u << 3) | (1u << 2) | (3u << 10) | 2u;

    *(uint32_t *)(Pcr + 0x10) = (uint32_t)(uintptr_t)Prcb;
    *(uint32_t *)(Prcb + 0xFF0) = (uint32_t)(uintptr_t)(PanicStack + sizeof(PanicStack));

    __asm__ volatile("mcr p15, 0, %0, c13, c0, 4" :: "r"((uintptr_t)Pcr | 0x5));
    __asm__ volatile("mcr p15, 0, %0, c12, c0, 0" :: "r"(KiArmVectorTable));
    __asm__ volatile("mcr p15, 0, %0, c2, c0, 2" :: "r"(0));
    __asm__ volatile("mcr p15, 0, %0, c2, c0, 0" :: "r"(L1));
    __asm__ volatile("mcr p15, 0, %0, c3, c0, 0" :: "r"(0x55555555));
    __asm__ volatile("mcr p15, 0, %0, c8, c7, 0" :: "r"(0));
    __asm__ volatile("mrc p15, 0, %0, c1, c0, 2" : "=r"(i));
    __asm__ volatile("mcr p15, 0, %0, c1, c0, 2" :: "r"(i | 0x00F00000));
    __asm__ volatile("isb");
    __asm__ volatile("vmsr fpexc, %0" :: "r"(0x40000000));
    __asm__ volatile("mrc p15, 0, %0, c1, c0, 0" : "=r"(Sctlr));
    Sctlr |= (1u << 30) | 1u;
    Sctlr &= ~(1u << 13);
    __asm__ volatile("dsb\n\tmcr p15, 0, %0, c1, c0, 0\n\tisb" :: "r"(Sctlr) : "memory");

#if SCENARIO == 1
    OverflowSp = STACK_SECTION + 0x40;
    RunOnStack(OverflowSp);
#else
    FaultingLoad(GUARD_SECTION + 0x1234);
#endif
}
