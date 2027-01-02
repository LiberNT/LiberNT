/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Generate native Alpha assembly offsets from SDK types
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */
#include <stddef.h>
#include <stdint.h>
#include <ntifs.h>
#include <ndk/ketypes.h>

typedef struct
{
    char Type;
    char Name[55];
    uint64_t Value;
} ALPHA_ASM_DEFINITION;

_Static_assert(sizeof(ALPHA_ASM_DEFINITION) == 64, "geninc record width");
_Static_assert(offsetof(ALPHA_ASM_DEFINITION, Value) == 56, "geninc value offset");

#define ALPHA_SIZE(Name, Type) {2, #Name, sizeof(Type)}
#define ALPHA_OFFSET(Name, Type, Field) {2, #Name, offsetof(Type, Field)}

__attribute__((section(".asmdef")))
const ALPHA_ASM_DEFINITION AlphaAsmDefinitions[] =
{
    ALPHA_SIZE(KTHREAD_BYTES, KTHREAD),
    ALPHA_SIZE(KPROCESS_BYTES, KPROCESS),
    ALPHA_SIZE(KPRCB_BYTES, KPRCB),
    ALPHA_SIZE(KPCR_BYTES, KPCR),
    ALPHA_OFFSET(PCR_PRCB, KPCR, Prcb),
    ALPHA_OFFSET(PRCB_CURRENT, KPRCB, CurrentThread),
    ALPHA_OFFSET(PS_CPU, KPROCESSOR_STATE, SpecialRegisters.Cpu),
    ALPHA_OFFSET(PS_ROOT_PFN, KPROCESSOR_STATE, SpecialRegisters.RootPfn),
    ALPHA_OFFSET(PS_SP, KPROCESSOR_STATE, SpecialRegisters.Sp),
    ALPHA_OFFSET(PS_GP, KPROCESSOR_STATE, SpecialRegisters.Gp),
    ALPHA_OFFSET(PS_PS, KPROCESSOR_STATE, SpecialRegisters.Ps),
    ALPHA_OFFSET(PS_SYSVAL, KPROCESSOR_STATE, SpecialRegisters.Sysval),
    ALPHA_SIZE(SW_BYTES, KSWITCH_FRAME),
    ALPHA_OFFSET(SW_S, KSWITCH_FRAME, S),
    ALPHA_OFFSET(SW_RA, KSWITCH_FRAME, Ra),
    ALPHA_OFFSET(SW_GP, KSWITCH_FRAME, Gp),
    ALPHA_OFFSET(SW_F, KSWITCH_FRAME, F),
    ALPHA_OFFSET(SW_FPCR, KSWITCH_FRAME, Fpcr),
    ALPHA_SIZE(START_BYTES, KSTART_FRAME),
    ALPHA_OFFSET(START_SYSTEM, KSTART_FRAME, SystemRoutine),
    ALPHA_OFFSET(START_ROUTINE, KSTART_FRAME, StartRoutine),
    ALPHA_OFFSET(START_CONTEXT, KSTART_FRAME, StartContext),
    ALPHA_OFFSET(START_RETURN, KSTART_FRAME, Return),
    ALPHA_OFFSET(THREAD_KERNEL_STACK, KTHREAD, KernelStack),
    ALPHA_OFFSET(THREAD_STACK_LIMIT, KTHREAD, StackLimit),
    ALPHA_OFFSET(SW_UNIQUE, KSWITCH_FRAME, Unique),
    ALPHA_OFFSET(SW_USP, KSWITCH_FRAME, UserSp),
    ALPHA_SIZE(TF_BYTES, KTRAP_FRAME),
    ALPHA_OFFSET(CX_F, CONTEXT, F),
    ALPHA_OFFSET(CX_R, CONTEXT, R),
    ALPHA_OFFSET(CX_FPCR, CONTEXT, Fpcr),
    ALPHA_OFFSET(CX_SOFT, CONTEXT, SoftFpcr),
    ALPHA_OFFSET(CX_PC, CONTEXT, Fir),
    ALPHA_OFFSET(CX_PS, CONTEXT, Psr),
    ALPHA_OFFSET(CX_FLAGS, CONTEXT, ContextFlags),
    ALPHA_OFFSET(CX_FILL, CONTEXT, Fill),
    ALPHA_OFFSET(TF_PAL, KTRAP_FRAME, Pal),
    ALPHA_OFFSET(TF_ARGS, KTRAP_FRAME, Arguments),
    ALPHA_OFFSET(TF_PREV, KTRAP_FRAME, Previous),
    ALPHA_OFFSET(TF_UNIQUE, KTRAP_FRAME, Unique),
    ALPHA_OFFSET(TF_USP, KTRAP_FRAME, UserSp),
    ALPHA_OFFSET(TF_KIND, KTRAP_FRAME, EntryKind),
    ALPHA_OFFSET(TF_FLAGS, KTRAP_FRAME, Flags),
    ALPHA_OFFSET(TF_FEN, KTRAP_FRAME, Fen),
    ALPHA_SIZE(UES_BYTES, KUSER_EXCEPTION_STACK),
    ALPHA_OFFSET(UES_CONTEXT, KUSER_EXCEPTION_STACK, Context),
    ALPHA_OFFSET(UES_RECORD, KUSER_EXCEPTION_STACK, ExceptionRecord),
    {0, "", 0}
};
