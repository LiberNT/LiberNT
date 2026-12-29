/*
 * PROJECT:     LiberNT NDK
 * LICENSE:     GPL-3.0 (https://spdx.org/licenses/GPL-3.0)
 * PURPOSE:     LoongArch64 processor declarations and WoW64 descriptor layout
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#define SYNCH_LEVEL 12

#define LA64_CSR_PCR 0x30
#define LA64_CSR_SCRATCH 0x31
#define LA64_SAVE_REGISTERS 2
#define LA64_KPCR_SELF 0x00
#define LA64_KPCR_CURRENT_PRCB 0x08
#define LA64_KPCR_CURRENT_IRQL 0x10
#define LA64_KPCR_INITIAL_STACK 0x18
#define LA64_KPCR_TRAP_SCRATCH 0x20
#define LA64_KPCR_TRAP_SLOTS 8
#define LA64_KPCR_PRCB 0x60
#define LA64_KPCR_ALIGNMENT 64
#define LA64_KTRAP_FRAME_PREVIOUS_MODE 0x01
#define LA64_KTRAP_FRAME_PREVIOUS_IRQL 0x02
#define LA64_KTRAP_FRAME_LINK 0x08
#define LA64_KTRAP_FRAME_ERA 0x10
#define LA64_KTRAP_FRAME_PRMD 0x18
#define LA64_KTRAP_FRAME_ESTAT 0x20
#define LA64_KTRAP_FRAME_BADV 0x28
#define LA64_KTRAP_FRAME_BADI 0x30
#define LA64_KTRAP_FRAME_EUEN 0x38
#define LA64_KTRAP_FRAME_R1 0x40
#define LA64_KTRAP_FRAME_GPR(n) (LA64_KTRAP_FRAME_R1 + 8 * ((n) - 1))
#define LA64_KTRAP_FRAME_FCC 0x138
#define LA64_KTRAP_FRAME_F 0x148
#define LA64_KTRAP_FRAME_LENGTH 0x250
#define LA64_KSWITCH_FRAME_S0 0x00
#define LA64_KSWITCH_FRAME_FP 0x48
#define LA64_KSWITCH_FRAME_RA 0x50
#define LA64_KSWITCH_FRAME_F 0x58
#define LA64_KSWITCH_FRAME_APC_BYPASS 0x98
#define LA64_KSWITCH_FRAME_LENGTH 0xA0
#define LA64_KSTART_FRAME_SYSTEM_ROUTINE 0x00
#define LA64_KSTART_FRAME_START_ROUTINE 0x08
#define LA64_KSTART_FRAME_START_CONTEXT 0x10
#define LA64_KSTART_FRAME_LENGTH 0x20
#define LA64_KEXCEPTION_FRAME_S0 0x00
#define LA64_KEXCEPTION_FRAME_FP 0x48
#define LA64_KEXCEPTION_FRAME_RA 0x50
#define LA64_KEXCEPTION_FRAME_F 0x60
#define LA64_KCALLOUT_FRAME_OUTPUT_BUFFER 0xB8
#define LA64_KCALLOUT_FRAME_OUTPUT_LENGTH 0xC0
#define LA64_KCALLOUT_FRAME_LENGTH 0xD0

#define KEXCEPTION_ACTIVE_INTERRUPT_FRAME 0
#define KEXCEPTION_ACTIVE_EXCEPTION_FRAME 1
#define KEXCEPTION_ACTIVE_SERVICE_FRAME 2

#define IPI_APC 1
#define IPI_DPC 2
#define IPI_FREEZE 4
#define IPI_PACKET_READY 6
#define IPI_SYNCH_REQUEST 16

#define IPI_FROZEN_STATE_RUNNING 0
#define IPI_FROZEN_STATE_FROZEN 2
#define IPI_FROZEN_STATE_THAW 3
#define IPI_FROZEN_STATE_OWNER 4
#define IPI_FROZEN_STATE_TARGET_FREEZE 5
#define IPI_FROZEN_STATE_SAVING 6
#define IPI_FROZEN_FLAG_ACTIVE 0x20

#define PRCB_MAJOR_VERSION 1
#define PRCB_BUILD_DEBUG 1
#define PRCB_BUILD_UNIPROCESSOR 2

#define NUMBER_POOL_LOOKASIDE_LISTS 32
#define INITIAL_STALL_COUNT 100
#define DOUBLE_FAULT_STACK_SIZE KERNEL_STACK_SIZE
#define PROCESSOR_POWER_STATE_LEGACY_AREA_SIZE 0x170

#ifndef __ASSEMBLER__

#ifndef NTOS_MODE_USER
#include <potypes.h>
#endif

typedef struct _KTRAP_FRAME *PKTRAP_FRAME;
typedef struct _KPROCESSOR_STATE *PKPROCESSOR_STATE;
typedef struct _KEXCEPTION_FRAME *PKEXCEPTION_FRAME;
typedef struct _KCALLOUT_FRAME *PKCALLOUT_FRAME;

#ifndef _LDT_ENTRY_DEFINED
#define _LDT_ENTRY_DEFINED
typedef struct _LDT_ENTRY
{
    USHORT LimitLow;
    USHORT BaseLow;
    union
    {
        struct
        {
            UCHAR BaseMid, Flags1, Flags2, BaseHi;
        } Bytes;
        struct
        {
            ULONG BaseMid : 8;
            ULONG Type : 5;
            ULONG Dpl : 2;
            ULONG Pres : 1;
            ULONG LimitHi : 4;
            ULONG Sys : 1;
            ULONG Reserved_0 : 1;
            ULONG Default_Big : 1;
            ULONG Granularity : 1;
            ULONG BaseHi : 8;
        } Bits;
    } HighWord;
} LDT_ENTRY, *PLDT_ENTRY, *LPLDT_ENTRY;
#endif

typedef struct DECLSPEC_ALIGN(16) _KTRAP_FRAME
{
    UCHAR ExceptionActive;
    KPROCESSOR_MODE PreviousMode;
    KIRQL PreviousIrql;
    UCHAR Reserved0[5];
    struct _KTRAP_FRAME *TrapFrame;
    ULONG64 Era;
    ULONG64 Prmd;
    ULONG64 Estat;
    ULONG64 Badv;
    ULONG64 Badi;
    ULONG64 Euen;
    ULONG64 Ra;
    ULONG64 Tp;
    ULONG64 Sp;
    ULONG64 A0, A1, A2, A3, A4, A5, A6, A7;
    ULONG64 T0, T1, T2, T3, T4, T5, T6, T7, T8;
    ULONG64 X0;
    ULONG64 Fp;
    ULONG64 S0, S1, S2, S3, S4, S5, S6, S7, S8;
    ULONG64 Fcc;
    ULONG Fcsr;
    ULONG Reserved1;
    ULONG64 F[32];
} KTRAP_FRAME;

typedef struct DECLSPEC_ALIGN(16) _KEXCEPTION_FRAME
{
    ULONG64 S0, S1, S2, S3, S4, S5, S6, S7, S8;
    ULONG64 Fp;
    ULONG64 Ra;
    ULONG64 Reserved;
    ULONG64 F[8];
} KEXCEPTION_FRAME;

typedef struct DECLSPEC_ALIGN(16) _KSWITCH_FRAME
{
    ULONG64 S0, S1, S2, S3, S4, S5, S6, S7, S8;
    ULONG64 Fp;
    ULONG64 Ra;
    ULONG64 F[8];
    KIRQL ApcBypass;
    UCHAR Reserved[7];
} KSWITCH_FRAME, *PKSWITCH_FRAME;

typedef struct DECLSPEC_ALIGN(16) _KSTART_FRAME
{
    ULONG64 SystemRoutine;
    ULONG64 StartRoutine;
    ULONG64 StartContext;
    ULONG64 Return;
} KSTART_FRAME, *PKSTART_FRAME;

typedef struct _MACHINE_FRAME
{
    ULONG64 Sp;
    ULONG64 Pc;
} MACHINE_FRAME, *PMACHINE_FRAME;

typedef struct DECLSPEC_ALIGN(16) _KCALLOUT_FRAME
{
    KEXCEPTION_FRAME ExceptionFrame;
    PVOID CallbackStack;
    PVOID InitialStack;
    PKTRAP_FRAME TrapFrame;
    PVOID *OutputBuffer;
    PULONG OutputLength;
    ULONG64 Reserved;
} KCALLOUT_FRAME;

typedef struct DECLSPEC_ALIGN(16) _UCALLOUT_FRAME
{
    PVOID Buffer;
    ULONG Length;
    ULONG ApiNumber;
    MACHINE_FRAME MachineFrame;
} UCALLOUT_FRAME, *PUCALLOUT_FRAME;

typedef struct _KSPECIAL_REGISTERS
{
    ULONG64 Crmd;
    ULONG64 Prmd;
    ULONG64 Euen;
    ULONG64 Misc;
    ULONG64 Ecfg;
    ULONG64 Estat;
    ULONG64 Era;
    ULONG64 Badv;
    ULONG64 Badi;
    ULONG64 Eentry;
    ULONG64 Asid;
    ULONG64 Pgdl;
    ULONG64 Pgdh;
    ULONG64 Pwcl;
    ULONG64 Pwch;
    ULONG64 Stlbps;
    ULONG64 Tlbrentry;
    ULONG64 Dmw[4];
    ULONG64 Tcfg;
    ULONG64 Tid;
    ULONG64 Save[LA64_SAVE_REGISTERS];
} KSPECIAL_REGISTERS, *PKSPECIAL_REGISTERS;

#ifndef NTOS_MODE_USER
typedef struct DECLSPEC_ALIGN(16) _KPROCESSOR_STATE
{
    KSPECIAL_REGISTERS SpecialRegisters;
    CONTEXT ContextFrame;
} KPROCESSOR_STATE;

typedef struct _KPRCB
{
    USHORT Number;
    USHORT Reserved0[3];
    struct _KTHREAD *CurrentThread;
    struct _KTHREAD *NextThread;
    struct _KTHREAD *IdleThread;
    KSPIN_LOCK PrcbLock;
    KAFFINITY SetMember;
    KAFFINITY MultiThreadProcessorSet;
    struct _KNODE *ParentNode;
    PCONTEXT Context;
    ULONG MHz;
    ULONG KeSystemCalls;
    ULONG KeContextSwitches;
    ULONG KeExceptionDispatchCount;
    ULONG KeAlignmentFixupCount;
    ULONG ReadySummary;
    ULONG QueueIndex;
    volatile UCHAR QuantumEnd;
    volatile UCHAR IdleSchedule;
    volatile UCHAR Sleeping;
    UCHAR Reserved1;
    volatile ULONG IpiFrozen;
    volatile LONG RequestSummary;
    KSPIN_LOCK WaitLock;
    LIST_ENTRY WaitListHead;
    SINGLE_LIST_ENTRY DeferredReadyListHead;
    LIST_ENTRY DispatcherReadyListHead[MAXIMUM_PRIORITY];
    KDPC_DATA DpcData[2];
    PVOID DpcStack;
    LONG MaximumDpcQueueDepth;
    ULONG DpcRequestRate;
    ULONG MinimumDpcRate;
    ULONG DpcLastCount;
    ULONG AdjustDpcThreshold;
    UCHAR ThreadDpcEnable;
    volatile UCHAR DpcRoutineActive;
    volatile UCHAR DpcInterruptRequested;
    volatile UCHAR DpcThreadActive;
    volatile UCHAR DpcThreadRequested;
    UCHAR Reserved2[3];
    KEVENT DpcGate;
    KDPC CallDpc;
    ULONG DpcTimeCount;
    ULONG DpcTimeLimitTicks;
    ULONG DpcWatchdogCount;
    ULONG DpcWatchdogPeriodTicks;
    ULONG InterruptCount;
    ULONG KernelTime;
    ULONG UserTime;
    ULONG DpcTime;
    ULONG InterruptTime;
    LONG ClockKeepAlive;
    ULONG64 StartCycles;
    volatile ULONG64 CycleTime;
    KSPIN_LOCK_QUEUE LockQueue[LockQueueMaximumLock];
    KSPIN_LOCK_QUEUE TimerTableLockQueue[LOCK_QUEUE_TIMER_TABLE_LOCKS];
    PP_LOOKASIDE_LIST PPLookasideList[16];
    GENERAL_LOOKASIDE_POOL PPNPagedLookasideList[NUMBER_POOL_LOOKASIDE_LISTS];
    GENERAL_LOOKASIDE_POOL PPPagedLookasideList[NUMBER_POOL_LOOKASIDE_LISTS];
    ULONG CcFastReadNoWait;
    ULONG CcFastReadWait;
    ULONG CcFastReadNotPossible;
    ULONG CcCopyReadNoWait;
    ULONG CcCopyReadWait;
    ULONG CcCopyReadNoWaitMiss;
    volatile LONG IoReadOperationCount;
    volatile LONG IoWriteOperationCount;
    volatile LONG IoOtherOperationCount;
    ULONG Reserved3;
    LARGE_INTEGER IoReadTransferCount;
    LARGE_INTEGER IoWriteTransferCount;
    LARGE_INTEGER IoOtherTransferCount;
    volatile LONG MmPageFaultCount;
    volatile LONG MmCopyOnWriteCount;
    volatile LONG MmTransitionCount;
    volatile LONG MmDemandZeroCount;
    volatile LONG MmPageReadCount;
    volatile LONG MmPageReadIoCount;
    volatile LONG MmDirtyPagesWriteCount;
    volatile LONG MmDirtyWriteIoCount;
    volatile LONG MmMappedPagesWriteCount;
    volatile LONG MmMappedWriteIoCount;
    volatile LONG MmCacheTransitionCount;
    volatile LONG MmCacheReadCount;
    volatile LONG MmCacheIoCount;
    ULONG Reserved4;
    PROCESSOR_POWER_STATE PowerState;
    KPROCESSOR_STATE ProcessorState;
} KPRCB;
#else
typedef struct _KPRCB
{
    USHORT Number;
    USHORT Reserved0[3];
    struct _KTHREAD *CurrentThread;
    struct _KTHREAD *NextThread;
    struct _KTHREAD *IdleThread;
} KPRCB;
#endif

typedef struct DECLSPEC_ALIGN(LA64_KPCR_ALIGNMENT) _KPCR
{
    struct _KPCR *Self;
    PKPRCB CurrentPrcb;
    KIRQL CurrentIrql;
    KIRQL MaskIrql;
    USHORT InterruptEnable;
    ULONG Reserved1;
    ULONG64 InitialStack;
    ULONG64 TrapScratch[LA64_KPCR_TRAP_SLOTS];
    KPRCB Prcb;
} KPCR, *PKPCR;

typedef struct _KPCR KIPCR, *PKIPCR;

#ifndef NTOS_MODE_USER
FORCEINLINE
PKPCR
KeGetPcr(VOID)
{
    PKPCR Pcr;

    __asm__ volatile ("move %0, $r21" : "=r"(Pcr));
    return Pcr;
}

FORCEINLINE
PKPRCB
KeGetCurrentPrcb(VOID)
{
    return &KeGetPcr()->Prcb;
}
#endif

#endif
