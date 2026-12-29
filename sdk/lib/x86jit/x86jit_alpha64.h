/*
 * PROJECT:     LiberNT Alpha64 Unified x86 DBT Library (sdk/lib/x86jit)
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Shared tiered x86-to-Alpha64 (EV6/EV67) execution engine
 *              supporting MODE_REAL16/PM16/PM32/LONG64 and pluggable memory policies.
 */

#ifndef _X86JIT_ALPHA64_H_
#define _X86JIT_ALPHA64_H_

#pragma once

#include <windef.h>
#include <winbase.h>
#include <fast486.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum _X86JIT_CPU_MODE
{
    X86JIT_MODE_REAL16 = 0,
    X86JIT_MODE_PM16   = 1,
    X86JIT_MODE_PM32   = 2,
    X86JIT_MODE_LONG64 = 3
} X86JIT_CPU_MODE;

typedef enum _X86JIT_MEM_POLICY
{
    X86JIT_MEM_POLICY_OFFSET_BASE  = 0, /* ntvdm64: GuestBase + offset */
    X86JIT_MEM_POLICY_ZERO_BASE_32 = 1, /* wow64x86: flat 32-bit in low 4 GB */
    X86JIT_MEM_POLICY_DIRECT_64    = 2  /* amd64emu: direct 1:1 64-bit VA */
} X86JIT_MEM_POLICY;

typedef struct _X86JIT_ALPHA_CAPS
{
    ULONG64 AmaskRaw;
    BOOLEAN HasBwx; /* EV56+ (amask(0x107) & 0x001) == 0 */
    BOOLEAN HasFix; /* EV6+  (amask(0x107) & 0x002) == 0: sqrts/sqrtt/itofs/itoft/ftois/ftoit */
    BOOLEAN HasCix; /* EV67+ (amask(0x107) & 0x004) == 0: ctlz/cttz/ctpop */
    BOOLEAN HasMvi; /* EV56+/EV67 (amask(0x107) & 0x100) == 0: minub8/maxub8/pkwb/unpkbw/perr */
} X86JIT_ALPHA_CAPS;

/* 32 MB VDM guest address space with 64 KB lower & upper guard pages */
#define X86JIT_SAS64_SIZE           (32U * 1024U * 1024U)
#define X86JIT_SAS64_GUARD_SIZE     (64U * 1024U)
#define X86JIT_SAS64_CONV_END       0x000A0000U
#define X86JIT_SAS64_VGA_START      0x000A0000U
#define X86JIT_SAS64_VGA_END        0x000C0000U
#define X86JIT_SAS64_HMA_START      0x00100000U
#define X86JIT_SAS64_HMA_SIZE       0x00010000U
#define X86JIT_SAS64_PAGE_SIZE      8192U
#define X86JIT_SAS64_NUM_PAGES      (X86JIT_SAS64_SIZE / X86JIT_SAS64_PAGE_SIZE)

/* Tier 1 JIT arena & 64K hash table constants (v3 spec) */
#define X86JIT_ARENA_SIZE           (4U * 1024U * 1024U) /* 4 MB direct-branch arena */
#define X86JIT_HASH_ENTRIES         65536U               /* 64K entries * 32 bytes = 2 MB */
#define X86JIT_PROMOTE_THRESHOLD    4U                   /* hot-block threshold */
#define X86JIT_NATIVE_UNCOMPILABLE  ((PVOID)(ULONG_PTR)1) /* negative cache sentinel */

/* LazyFlagOp bit layout: (has_saved_cf << 17) | (saved_cf << 16) | (op_kind << 8) | width */
#define X86JIT_FLAG_OP_NONE         0U
#define X86JIT_FLAG_OP_ADD          1U
#define X86JIT_FLAG_OP_SUB          2U
#define X86JIT_FLAG_OP_LOGIC        3U
#define X86JIT_FLAG_OP_INC          4U
#define X86JIT_FLAG_OP_DEC          5U
#define X86JIT_FLAG_OP_SHL          6U
#define X86JIT_FLAG_OP_SHR          7U
#define X86JIT_FLAG_OP_SAR          8U
#define X86JIT_FLAG_SAVED_CF_BIT    (1ULL << 16)
#define X86JIT_FLAG_HAS_SAVED_CF    (1ULL << 17)

/* Compact Global Data Pointer (GDP) struct addressed via s0 ($9) in Tier 1 JIT */
typedef struct _X86JIT_GDP
{
    ULONG64 GuestBase;   /* +0x00 */
    ULONG64 DsHost;      /* +0x08 (GuestBase + DS.Base) */
    ULONG64 SsHost;      /* +0x10 (GuestBase + SS.Base) */
    ULONG64 Eax;         /* +0x18 */
    ULONG64 Ecx;         /* +0x20 */
    ULONG64 Edx;         /* +0x28 */
    ULONG64 Ebx;         /* +0x30 */
    ULONG64 Esp;         /* +0x38 */
    ULONG64 Ebp;         /* +0x40 */
    ULONG64 Esi;         /* +0x48 */
    ULONG64 Edi;         /* +0x50 */
    ULONG64 NextIp;      /* +0x58 (guest IP after block) */
    ULONG64 Flags;       /* +0x60 (materialized EFLAGS) */
    ULONG64 LazyOp;      /* +0x68 */
    ULONG64 LazyRes;     /* +0x70 */
    ULONG64 LazyA;       /* +0x78 */
    ULONG64 LazyB;       /* +0x80 */
    ULONG64 SliceCount;  /* +0x88 (max loop iterations per JIT call) */
    ULONG64 InstrsRan;   /* +0x90 (total guest x86 instructions executed in call) */
    ULONG64 CsBase;      /* +0x98 */
    ULONG64 ExitTramp;   /* +0xA0 (address of shared JitExitTrampoline loaded into RA) */
    ULONG64 EsHost;      /* +0xA8 (GuestBase + ES.Base) */
    ULONG64 CsHost;      /* +0xB0 (GuestBase + CS.Base) */
    ULONG64 Sregs[4];    /* +0xB8: [0]=ES, [1]=CS, [2]=SS, [3]=DS selectors */
    ULONG64 Mm[8];       /* +0xD8: MM0..MM7 (MM0..MM2 pinned in a4/a5/pv across JIT slices!) */
    ULONG64 MmxState;    /* +0x118: 0=untouched, 1=MMX active, 2=EMMS executed */
    ULONG64 Mask7F;      /* +0x120: 0x7F7F7F7F7F7F7F7F (SWAR PADDB/PSUBB) */
    ULONG64 Mask80;      /* +0x128: 0x8080808080808080 */
    ULONG64 Mask7FFF;    /* +0x130: 0x7FFF7FFF7FFF7FFF (SWAR PADDW/PSUBW) */
    ULONG64 Mask8000;    /* +0x138: 0x8000800080008000 */
    ULONG64 Mask00FF;    /* +0x140: 0x00FF00FF00FF00FF (EV67 MVI PACKUSWB clamp) */
} X86JIT_GDP;

/* 32-byte aligned hash table entry (64K * 32 = 2 MB) */
typedef struct _X86JIT_HASH_ENTRY
{
    ULONG   GuestLinearPc; /* +0x00 */
    ULONG   ModeFlags;     /* +0x04 */
    PVOID   NativeCode;    /* +0x08 */
    USHORT  GuestBytes;    /* +0x10 */
    USHORT  GuestInstrs;   /* +0x12 */
    ULONG   Generation;    /* +0x14 */
    ULONG64 ExecCount;     /* +0x18 */
} X86JIT_HASH_ENTRY;

typedef struct _X86JIT_SAS64
{
    PUCHAR RawAlloc;      /* Base of [LowerGuard | 32 MB Guest | UpperGuard] */
    PUCHAR GuestBase;     /* RawAlloc + 64 KB */
    ULONG  GuestSize;     /* 32 MB */
    BOOLEAN A20Enabled;
    BOOLEAN PlanarVga;    /* FALSE = shadow-RAM RW (Text/Mode 13h), TRUE = planar trap */
    USHORT TrueSmcCount[X86JIT_SAS64_NUM_PAGES];
    USHORT FalseShareCount[X86JIT_SAS64_NUM_PAGES];
    USHORT PageCodeMin[X86JIT_SAS64_NUM_PAGES];
    USHORT PageCodeMax[X86JIT_SAS64_NUM_PAGES];
    UCHAR  PageHasJit[X86JIT_SAS64_NUM_PAGES];
    UCHAR  PageProtected[X86JIT_SAS64_NUM_PAGES]; /* 1 = PAGE_READONLY armed for SMC VEH */
} X86JIT_SAS64, *PX86JIT_SAS64;

typedef struct _X86JIT_TIER1
{
    PUCHAR             ArenaBase;     /* 4 MB RWX arena */
    ULONG              ArenaUsed;
    ULONG              ArenaSize;
    ULONG              TrampolineBytes; /* Reserved prefix for shared enter/exit trampolines */
    PVOID              EnterTrampoline; /* ULONG64 (*)(X86JIT_GDP *Gdp, PVOID BlockCode) */
    PVOID              ExitTrampoline;  /* Shared exit stub pointed to by RA inside blocks */
    PVOID              VehHandle;       /* Vectored Exception Handler for PAGE_READONLY SMC */
#if defined(_M_ALPHA64) || defined(__alpha__)
    RUNTIME_FUNCTION   ArenaFuncEntry;  /* Alpha64 SEH unwind entry for 4 MB arena */
    BOOLEAN            FuncTableRegistered;
#endif
    PUCHAR             VerifyDsSnap;    /* 64 KB DS snapshot for --verify-jit memory rollback */
    PUCHAR             VerifySsSnap;    /* 64 KB SS snapshot for --verify-jit memory rollback */
    X86JIT_HASH_ENTRY *HashTable;     /* 2 MB 64K-entry table */
    USHORT             HotCount[X86JIT_HASH_ENTRIES];
    ULONG              Generation;
    X86JIT_GDP         Gdp;
    /* Stats */
    ULONG64            BlocksCompiled;
    ULONG64            BlockExecs;
    ULONG64            JitInstrsExecuted;
    ULONG64            Tier0FallbackInstrs;
    ULONG64            SmcInvalidations;
    ULONG64            VerifyBlocksChecked;
    ULONG64            VerifyDivergences;
} X86JIT_TIER1;

struct _X86JIT_ENGINE;

typedef VOID (*X86JIT_BOP_HANDLER)(struct _X86JIT_ENGINE *Engine, UCHAR BopCode);
typedef VOID (*X86JIT_IO_READ_HANDLER)(struct _X86JIT_ENGINE *Engine, USHORT Port, PVOID Buf, ULONG Count, UCHAR Size);
typedef VOID (*X86JIT_IO_WRITE_HANDLER)(struct _X86JIT_ENGINE *Engine, USHORT Port, PVOID Buf, ULONG Count, UCHAR Size);
typedef UCHAR (*X86JIT_INT_ACK_HANDLER)(struct _X86JIT_ENGINE *Engine);

typedef struct _X86JIT_ENGINE
{
    X86JIT_CPU_MODE   Mode;
    X86JIT_MEM_POLICY MemPolicy;
    X86JIT_ALPHA_CAPS AlphaCaps;
    X86JIT_SAS64      Sas;

    /* Tier 0 reference CPU (fast486 for 16/32-bit) */
    FAST486_STATE     Cpu;

    /* Tier 1 EV6/EV67 JIT state */
    X86JIT_TIER1      Tier1;

    /* Host callbacks */
    X86JIT_BOP_HANDLER      OnBop;
    X86JIT_IO_READ_HANDLER  OnIoRead;
    X86JIT_IO_WRITE_HANDLER OnIoWrite;
    X86JIT_INT_ACK_HANDLER  OnIntAck;
    PVOID                   UserContext;

    /* Control & diagnostics */
    BOOLEAN Running;
    BOOLEAN VerifyJit;
    BOOLEAN JitEnabled;
    ULONG64 StepsExecuted;
    ULONG64 BopCount;
} X86JIT_ENGINE, *PX86JIT_ENGINE;

/* Detect EV6/EV67 extensions with Alpha's inverted amask polarity */
VOID X86JitDetectAlphaCaps(X86JIT_ALPHA_CAPS *Caps);

/* Guest address space (SAS64) */
BOOL X86JitSasInit(PX86JIT_SAS64 Sas);
VOID X86JitSasDestroy(PX86JIT_SAS64 Sas);
VOID X86JitSasSetA20(PX86JIT_SAS64 Sas, BOOLEAN Enabled);
VOID X86JitSetA20(PX86JIT_ENGINE Engine, BOOLEAN Enabled);
VOID X86JitUnprotectPages(PX86JIT_ENGINE Engine, ULONG NormAddr, ULONG Length);
ULONG X86JitSasNormalizeAddr(const X86JIT_SAS64 *Sas, ULONG PhysAddr);
BOOL X86JitPrepareGuestWrite(PX86JIT_ENGINE Engine, ULONG PhysAddr, ULONG Length);
VOID X86JitSasRead(const X86JIT_SAS64 *Sas, ULONG PhysAddr, PVOID Buffer, ULONG Size);
VOID X86JitSasWrite(PX86JIT_ENGINE Engine, ULONG PhysAddr, LPCVOID Buffer, ULONG Size);

/* Tier 1 JIT lifecycle & execution */
BOOL X86JitTier1Init(PX86JIT_ENGINE Engine);
VOID X86JitTier1Destroy(PX86JIT_ENGINE Engine);
VOID X86JitTier1InvalidateAll(PX86JIT_ENGINE Engine);
VOID X86JitTier1InvalidateRange(PX86JIT_ENGINE Engine, ULONG PhysAddr, ULONG Length);
BOOLEAN X86JitTier1TryExec(PX86JIT_ENGINE Engine);

/* Stage 2 bring-up verification tests */
BOOL X86JitTestCrossCpuImb(VOID);
BOOL X86JitTestEv67FixCix(PX86JIT_ENGINE Engine);

/* Engine lifecycle & execution */
BOOL X86JitInit(PX86JIT_ENGINE Engine,
                X86JIT_CPU_MODE Mode,
                X86JIT_MEM_POLICY MemPolicy,
                X86JIT_BOP_HANDLER OnBop,
                X86JIT_IO_READ_HANDLER OnIoRead,
                X86JIT_IO_WRITE_HANDLER OnIoWrite,
                X86JIT_INT_ACK_HANDLER OnIntAck,
                PVOID UserContext);
VOID X86JitDestroy(PX86JIT_ENGINE Engine);
VOID X86JitReset(PX86JIT_ENGINE Engine);
VOID X86JitStep(PX86JIT_ENGINE Engine);
VOID X86JitRun(PX86JIT_ENGINE Engine, ULONG64 MaxSteps);
VOID X86JitStop(PX86JIT_ENGINE Engine);

#ifdef __cplusplus
}
#endif

#endif /* _X86JIT_ALPHA64_H_ */
