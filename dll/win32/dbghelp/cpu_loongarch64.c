/*
 * PROJECT:     LiberNT DbgHelp
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     LoongArch64 register access and frame-pointer stack walking
 * COPYRIGHT:   Copyright 2026 Zhou Ji Yang <yinglanxing@gmail.com>
 */

#include "ntstatus.h"
#include "dbghelp_private.h"

#define LA64_DWARF_BASE 0x10000

static BOOL
la64_get_addr(HANDLE Thread, const CONTEXT *Context, enum cpu_addr Kind, ADDRESS64 *Address)
{
    (void)Thread;
    if (!Context || !Address)
        return FALSE;
    switch (Kind)
    {
        case cpu_addr_pc:    Address->Offset = Context->Pc; break;
        case cpu_addr_stack: Address->Offset = Context->Sp; break;
        case cpu_addr_frame: Address->Offset = Context->Fp; break;
        default: return FALSE;
    }
    Address->Mode = AddrModeFlat;
    Address->Segment = 0;
    return TRUE;
}

static BOOL
la64_next_frame(struct cpu_stack_walk *Walk, CONTEXT *Context)
{
    ULONG64 Record[2] = {0};
    ULONG64 Frame = Context->Fp;

    if ((Frame & 15) || Frame <= Context->Sp || Frame - Context->Sp < sizeof(Record) ||
        !sw_read_mem(Walk, Frame - sizeof(Record), Record, sizeof(Record)) ||
        (Record[0] && (Record[0] <= Frame || (Record[0] & 15))) || !Record[1] || (Record[1] & 3))
        return FALSE;

    Context->Sp = Frame;
    Context->Fp = Record[0];
    Context->Pc = Record[1];
    Context->ContextFlags |= CONTEXT_UNWOUND_TO_CALL;
    return TRUE;
}

static BOOL
la64_stack_walk(struct cpu_stack_walk *Walk, STACKFRAME64 *Frame, union ctx *Registers)
{
    CONTEXT Next;

    if (!Registers || !Frame || !Registers->ctx.Pc || (Registers->ctx.Pc & 3))
        return FALSE;
    if (Frame->Reserved[0] && !la64_next_frame(Walk, &Registers->ctx))
        return FALSE;

    Frame->Reserved[0] = 1;
    la64_get_addr(NULL, &Registers->ctx, cpu_addr_pc, &Frame->AddrPC);
    la64_get_addr(NULL, &Registers->ctx, cpu_addr_stack, &Frame->AddrStack);
    la64_get_addr(NULL, &Registers->ctx, cpu_addr_frame, &Frame->AddrFrame);
    Next = Registers->ctx;
    Frame->AddrReturn.Mode = AddrModeFlat;
    Frame->AddrReturn.Segment = 0;
    Frame->AddrReturn.Offset = la64_next_frame(Walk, &Next) ? Next.Pc : 0;
    Frame->FuncTableEntry = NULL;
    memset(Frame->Params, 0, sizeof(Frame->Params));
    Frame->Far = Frame->Virtual = TRUE;
    return TRUE;
}

static unsigned
la64_map_register(unsigned Reg, const struct module *Module, BOOL EhFrame)
{
    (void)Module;
    (void)EhFrame;
    return Reg < 64 ? LA64_DWARF_BASE + Reg : CV_REG_NONE;
}

static void *
la64_fetch_register(union ctx *Context, unsigned Reg, unsigned *Size)
{
    if (!Size)
        return NULL;
    *Size = 0;
    Reg -= LA64_DWARF_BASE;
    if (!Context || Reg >= 64)
        return NULL;
    *Size = sizeof(ULONG64);
    return Reg < 32 ? &Context->ctx.R[Reg] : &Context->ctx.F[Reg - 32];
}

static const char *
la64_register_name(unsigned Reg)
{
    static const char *const Names[] = {
        "zero", "ra", "tp", "sp", "a0", "a1", "a2", "a3", "a4", "a5", "a6", "a7",
        "t0", "t1", "t2", "t3", "t4", "t5", "t6", "t7", "t8", "r21", "fp", "s0",
        "s1", "s2", "s3", "s4", "s5", "s6", "s7", "s8",
        "f0", "f1", "f2", "f3", "f4", "f5", "f6", "f7", "f8", "f9", "f10", "f11",
        "f12", "f13", "f14", "f15", "f16", "f17", "f18", "f19", "f20", "f21", "f22",
        "f23", "f24", "f25", "f26", "f27", "f28", "f29", "f30", "f31"};
    Reg -= LA64_DWARF_BASE;
    return Reg < ARRAY_SIZE(Names) ? Names[Reg] : "unavailable";
}

static BOOL
la64_dump_thread(struct dump_context *Dump, unsigned Index, unsigned Flags, const CONTEXT *Context)
{
    (void)Index;
    if (Context && Context->Pc && (Flags & ThreadWriteInstructionWindow))
        minidump_add_memory_block(Dump, Context->Pc & ~(ULONG64)0xfff, 0x1000, 0);
    return TRUE;
}

static BOOL
la64_dump_module(struct dump_context *Dump, unsigned Index, unsigned Flags)
{
    (void)Dump;
    (void)Index;
    (void)Flags;
    return FALSE;
}

struct cpu cpu_loongarch64 =
{
    IMAGE_FILE_MACHINE_LOONGARCH64, sizeof(ULONG64), LA64_DWARF_BASE + 22,
    la64_get_addr, la64_stack_walk, NULL, la64_map_register, la64_fetch_register,
    la64_register_name, la64_dump_thread, la64_dump_module
};
