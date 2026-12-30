/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     RtlVirtualUnwind restores the ARM64EC context an MSFT_OP_EC_CONTEXT frame saved
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

#define CODE_RVA    0x1000
#define XDATA_RVA   0x2000
#define CONTEXT_RVA 0x3000
#define IMAGE_SIZE  0x5000
#define SENTINEL    0x5EAD5EAD5EAD5EADULL

static ULONG64
Pattern(
    _In_ ULONG Index)
{
    return 0x0101010101010101ULL * (Index + 1) + 0x1000000000000ULL * Index;
}

START_TEST(RtlVirtualUnwindEcContext)
{
    KNONVOLATILE_CONTEXT_POINTERS Pointers;
    RUNTIME_FUNCTION Function;
    PARM64EC_NT_CONTEXT Ec;
    PEXCEPTION_ROUTINE Handler;
    PVOID HandlerData = NULL;
    ULONG64 Establisher = 0;
    CONTEXT Context;
    PUCHAR Image;
    ULONG i;

    Image = VirtualAlloc(NULL, IMAGE_SIZE, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    ok(Image != NULL, "VirtualAlloc failed: %lu\n", GetLastError());
    if (!Image)
        return;

    *(PULONG)(Image + XDATA_RVA) = 4 | (1UL << 27);
    Image[XDATA_RVA + 4] = 0xEB;
    Image[XDATA_RVA + 5] = 0xE4;
    Image[XDATA_RVA + 6] = 0xE3;
    Image[XDATA_RVA + 7] = 0xE3;
    RtlZeroMemory(&Function, sizeof(Function));
    Function.BeginAddress = CODE_RVA;
    Function.UnwindData = XDATA_RVA;

    Ec = (PARM64EC_NT_CONTEXT)(Image + CONTEXT_RVA);
    Ec->ContextFlags = CONTEXT_AMD64_CONTROL | CONTEXT_AMD64_INTEGER | CONTEXT_AMD64_FLOATING_POINT;
    Ec->X0 = Pattern(0);
    Ec->X1 = Pattern(1);
    Ec->X2 = Pattern(2);
    Ec->X3 = Pattern(3);
    Ec->X4 = Pattern(4);
    Ec->X5 = Pattern(5);
    Ec->X6 = Pattern(6);
    Ec->X7 = Pattern(7);
    Ec->X8 = Pattern(8);
    Ec->X9 = Pattern(9);
    Ec->X10 = Pattern(10);
    Ec->X11 = Pattern(11);
    Ec->X12 = Pattern(12);
    Ec->X15 = Pattern(15);
    Ec->X16_0 = 0x1601;
    Ec->X16_1 = 0x1602;
    Ec->X16_2 = 0x1603;
    Ec->X16_3 = 0x1604;
    Ec->X17_0 = 0x1701;
    Ec->X17_1 = 0x1702;
    Ec->X17_2 = 0x1703;
    Ec->X17_3 = 0x1704;
    Ec->X19 = Pattern(19);
    Ec->X20 = Pattern(20);
    Ec->X21 = Pattern(21);
    Ec->X22 = Pattern(22);
    Ec->X25 = Pattern(25);
    Ec->X26 = Pattern(26);
    Ec->X27 = Pattern(27);
    Ec->Fp = Pattern(29);
    Ec->Lr = Pattern(30);
    Ec->Sp = (ULONG64)(ULONG_PTR)(Image + CONTEXT_RVA + 0x1000);
    Ec->Pc = (ULONG64)(ULONG_PTR)(Image + CODE_RVA + 0x40);
    for (i = 0; i < 16; i++)
    {
        Ec->V[i].Low = Pattern(32 + 2 * i);
        Ec->V[i].High = Pattern(33 + 2 * i);
    }
    Ec->AMD64_EFlags = 0x0001 | 0x0040 | 0x0080 | 0x0800;
    Ec->AMD64_MxCsr = 0x1F80;

    RtlZeroMemory(&Context, sizeof(Context));
    RtlZeroMemory(&Pointers, sizeof(Pointers));
    Context.ContextFlags = CONTEXT_FULL;
    Context.X13 = SENTINEL;
    Context.X14 = SENTINEL;
    Context.X23 = SENTINEL;
    Context.X24 = SENTINEL;
    Context.X28 = SENTINEL;
    Context.Sp = (ULONG64)(ULONG_PTR)Ec;
    Context.Pc = (ULONG64)(ULONG_PTR)(Image + CODE_RVA + 8);
    Context.Lr = 0xBADBADBADBADBAD0ULL;

    Handler = RtlVirtualUnwind(UNW_FLAG_NHANDLER, (ULONG64)(ULONG_PTR)Image, Context.Pc, &Function,
                               &Context, &HandlerData, &Establisher, &Pointers);

    ok(Handler == NULL, "handler %p\n", Handler);
    ok(Context.Pc == Ec->Pc, "Pc %I64x, expected %I64x\n", Context.Pc, Ec->Pc);
    ok(Context.Sp == Ec->Sp, "Sp %I64x, expected %I64x\n", Context.Sp, Ec->Sp);
    ok(Context.Fp == Ec->Fp, "Fp %I64x\n", Context.Fp);
    ok(Context.Lr == Ec->Lr, "Lr %I64x\n", Context.Lr);
    ok(Establisher == Ec->Sp, "establisher frame %I64x, expected %I64x\n", Establisher, Ec->Sp);
    ok((Context.ContextFlags & CONTEXT_UNWOUND_TO_CALL) == 0, "ContextFlags %lx\n", Context.ContextFlags);
    for (i = 0; i <= 12; i++)
        ok(Context.X[i] == Pattern(i), "X%lu %I64x, expected %I64x\n", i, Context.X[i], Pattern(i));
    ok(Context.X15 == Pattern(15), "X15 %I64x\n", Context.X15);
    ok(Context.X16 == 0x1604160316021601ULL, "X16 %I64x\n", Context.X16);
    ok(Context.X17 == 0x1704170317021701ULL, "X17 %I64x\n", Context.X17);
    for (i = 19; i <= 22; i++)
        ok(Context.X[i] == Pattern(i), "X%lu %I64x, expected %I64x\n", i, Context.X[i], Pattern(i));
    for (i = 25; i <= 27; i++)
        ok(Context.X[i] == Pattern(i), "X%lu %I64x, expected %I64x\n", i, Context.X[i], Pattern(i));
    ok(Context.X13 == 0, "X13 %I64x\n", Context.X13);
    ok(Context.X14 == 0, "X14 %I64x\n", Context.X14);
    ok(Context.X23 == 0, "X23 %I64x\n", Context.X23);
    ok(Context.X24 == 0, "X24 %I64x\n", Context.X24);
    ok(Context.X28 == 0, "X28 %I64x\n", Context.X28);
    for (i = 0; i < 16; i++)
    {
        ok(Context.V[i].Low == Ec->V[i].Low && Context.V[i].High == Ec->V[i].High,
           "V%lu %I64x:%I64x\n", i, Context.V[i].High, Context.V[i].Low);
    }
    ok(Context.Cpsr == 0xF0000000, "Cpsr %lx\n", Context.Cpsr);
    ok(Context.Fpcr == 0, "Fpcr %lx\n", Context.Fpcr);
    ok(Context.Fpsr == 0, "Fpsr %lx\n", Context.Fpsr);
    for (i = 0; i < 8; i++)
    {
        ok((&Pointers.D8)[i] == &Ec->V[8 + i].Low, "D%lu pointer %p, expected %p\n",
           8 + i, (&Pointers.D8)[i], &Ec->V[8 + i].Low);
    }

    VirtualFree(Image, 0, MEM_RELEASE);
}
