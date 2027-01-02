/*
 * PROJECT:     LiberNT AMD64 emulation host (Alpha64 EV67 JIT)
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Shared JIT structures, L1 lookup table, and core interfaces
 */

#pragma once

#include "../amd64emu.h"

#define EMU_JIT_L1_BITS      14
#define EMU_JIT_L1_SIZE      (1u << EMU_JIT_L1_BITS)
#define EMU_JIT_L1_MASK      (EMU_JIT_L1_SIZE - 1u)

#define EMU_JIT_ARENA_SIZE   (128u * 1024u * 1024u) /* 128 MB shared RWX arena */
#define EMU_JIT_MAX_INSNS    64                    /* max x86-64 insns per basic block */
#define EMU_JIT_MAX_PCMAP    64

/* Per-thread direct-mapped L1 lookup entry (16 bytes) */
typedef struct _EMU_JIT_L1_ENTRY
{
    ULONG64 GuestRip;
    ULONG64 HostPc;
} EMU_JIT_L1_ENTRY;

/* Compact native-offset -> guest-offset entry for exact fault RIP recovery */
typedef struct _EMU_JIT_PCMAP
{
    USHORT HostOff;  /* in 4-byte EV67 instructions from Block->Code */
    USHORT GuestOff; /* in bytes from Block->GuestRip */
} EMU_JIT_PCMAP;

/* Compiled basic block descriptor (stored immediately before or alongside code) */
typedef struct _EMU_JIT_BLOCK
{
    ULONG64 GuestRip;
    ULONG   GuestLen;
    ULONG   CodeWords;   /* number of 32-bit EV67 instructions */
    ULONG   Epoch;
    USHORT  PcMapCount;
    USHORT  Flags;
    ULONG  *Code;
    EMU_JIT_PCMAP *PcMap;
} EMU_JIT_BLOCK;

/* Lazy EFLAGS opcodes */
enum
{
    JIT_FL_NONE  = 0,
    JIT_FL_ADD   = 1,
    JIT_FL_SUB   = 2,
    JIT_FL_LOGIC = 3,
    JIT_FL_INC   = 4,
    JIT_FL_DEC   = 5,
    JIT_FL_SHL   = 6,
    JIT_FL_SHR   = 7,
    JIT_FL_SAR   = 8,
    JIT_FL_IMUL  = 9,
    JIT_FL_FPCMP = 10
};

/* Offsets into EMU_CPU for JIT codegen (verified by C_ASSERT in cpu_interp.c) */
typedef struct _EMU_JIT_OFFSETS
{
    LONG GprBase;     /* offsetof(EMU_CPU, Regs.Gpr[0]) */
    LONG XmmBase;     /* offsetof(EMU_CPU, Xmm[0]) */
    LONG RipOff;      /* offsetof(EMU_CPU, Regs.Rip) */
    LONG EFlagsOff;   /* offsetof(EMU_CPU, EFlags) */
    LONG GuestTebOff; /* offsetof(EMU_CPU, GuestTeb) */
    LONG InsnRipOff;  /* offsetof(EMU_CPU, InsnRip) */
    LONG ParkOff;     /* offsetof(EMU_CPU, ParkRequested) */
    LONG LazyOpOff;   /* offsetof(EMU_CPU, LazyOp) */
    LONG LazySzOff;   /* offsetof(EMU_CPU, LazySz) */
    LONG LazyResOff;  /* offsetof(EMU_CPU, LazyRes) */
    LONG LazyAOff;    /* offsetof(EMU_CPU, LazyA) */
    LONG LazyBOff;    /* offsetof(EMU_CPU, LazyB) */
} EMU_JIT_OFFSETS;

extern EMU_JIT_OFFSETS EmuJitOff;

/* Assembly trampoline & instruction memory barrier (jit_trampoline.S) */
ULONG64 EmuJitEnter(PVOID Cpu, PVOID HostPc, PVOID L1Base);
VOID    EmuJitImb(VOID);

/* Cache & lifecycle (jit_cache.c) */
VOID            EmuJitInit(VOID);
EMU_JIT_L1_ENTRY *EmuJitAllocL1(VOID);
VOID            EmuJitFreeL1(EMU_JIT_L1_ENTRY *L1);
PVOID           EmuJitLookupOrCompile(PVOID Cpu, EMU_JIT_L1_ENTRY *L1, ULONG64 GuestRip, PULONG OutEpoch);
ULONG           EmuJitGetBlockInfo(ULONG64 GuestRip, PBOOLEAN OutHasMemWrite);
VOID            EmuJitGetStats(PULONG OutBlocks, PSIZE_T OutArenaUsed);
VOID            EmuJitInvalidateRange(ULONG64 Base, SIZE_T Size);
BOOLEAN         EmuJitIsCodeAddress(ULONG64 NativePc);
BOOLEAN         EmuJitResolveFaultRip(ULONG64 NativePc, PULONG64 OutGuestRip);
ULONG           EmuJitGetEpoch(VOID);

/* Translator (jit_translate.c) */
BOOLEAN         EmuJitTranslateBlock(ULONG64 GuestRip,
                                     ULONG *CodeOut,
                                     ULONG CodeCap,
                                     PULONG OutWords,
                                     PULONG OutGuestLen,
                                     EMU_JIT_PCMAP *PcMapOut,
                                     PUSHORT OutPcMapCount,
                                     PUSHORT OutFlags);

/* Stage 0 self-test */
BOOLEAN         EmuJitSelfTest(VOID);
