/*
 * PROJECT:     LiberNT SDK
 * LICENSE:     GPL-3.0 (https://spdx.org/licenses/GPL-3.0)
 * PURPOSE:     LoongArch64 kernel structure offsets for assembly
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

HEADER("Context"),
OFFSET(CxFlags, CONTEXT, ContextFlags),
OFFSET(CxPc, CONTEXT, Pc),
OFFSET(CxSp, CONTEXT, Sp),
SIZE(ContextLength, CONTEXT),
CONSTANT(CONTEXT_LOONGARCH64),

HEADER("Processor control region"),
OFFSET(PcSelf, KPCR, Self),
OFFSET(PcCurrentPrcb, KPCR, CurrentPrcb),
OFFSET(PcIrql, KPCR, CurrentIrql),
OFFSET(PcInitialStack, KPCR, InitialStack),
OFFSET(PcTrapScratch, KPCR, TrapScratch),
OFFSET(PcPrcb, KPCR, Prcb),
OFFSET(PcCurrentThread, KPCR, Prcb.CurrentThread),

HEADER("Processor control block"),
OFFSET(PbCurrentThread, KPRCB, CurrentThread),
OFFSET(PbNextThread, KPRCB, NextThread),
OFFSET(PbIdleThread, KPRCB, IdleThread),
OFFSET(PbDpcStack, KPRCB, DpcStack),

HEADER("Trap frame"),
OFFSET(TfPreviousMode, KTRAP_FRAME, PreviousMode),
OFFSET(TfPreviousIrql, KTRAP_FRAME, PreviousIrql),
OFFSET(TfTrapFrame, KTRAP_FRAME, TrapFrame),
OFFSET(TfEra, KTRAP_FRAME, Era),
OFFSET(TfPrmd, KTRAP_FRAME, Prmd),
OFFSET(TfEstat, KTRAP_FRAME, Estat),
SIZE(TrapFrameLength, KTRAP_FRAME),

HEADER("Switch frame"),
OFFSET(SwS0, KSWITCH_FRAME, S0),
OFFSET(SwRa, KSWITCH_FRAME, Ra),
OFFSET(SwApcBypass, KSWITCH_FRAME, ApcBypass),
SIZE(SwitchFrameLength, KSWITCH_FRAME),

HEADER("Start frame"),
OFFSET(SfSystemRoutine, KSTART_FRAME, SystemRoutine),
OFFSET(SfStartRoutine, KSTART_FRAME, StartRoutine),
OFFSET(SfStartContext, KSTART_FRAME, StartContext),
SIZE(StartFrameLength, KSTART_FRAME),

HEADER("Thread"),
OFFSET(ThPreviousMode, KTHREAD, PreviousMode),
OFFSET(ThTeb, KTHREAD, Teb),
