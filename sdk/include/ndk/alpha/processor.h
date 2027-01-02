/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF
 * PURPOSE:     Native Alpha processor state using existing scheduler fields
 */
#pragma once
#include <stdint.h>
#ifndef ALPHA_BOOT_STATE_TYPES_DEFINED
#define ALPHA_BOOT_STATE_TYPES_DEFINED
#ifndef ALPHA_BOOT_PCR_MAGIC
#define ALPHA_BOOT_PCR_MAGIC UINT64_C(0x3152435042544e41)
#endif
typedef struct AlphaBootPcr
{
    uint64_t Self, Magic;
    uint32_t Version, Size, Number, StartupPalIpl;
    uint64_t HardwareId, BootRootPfn, KernelGpVa, LoaderBlockVa, BootInfoVa;
    uint64_t PanicStackBaseVa, PanicStackTopVa, DpcStackBaseVa, DpcStackTopVa;
    uint64_t KernelStackBaseVa, KernelStackTopVa, Reserved;
} AlphaBootPcr;
typedef struct AlphaStartupState
{
    uint64_t Cpu, RootPfn, Sp, Gp, Ps, Sysval;
} AlphaStartupState;
#endif
#define SYNCH_LEVEL 12
#define NUMBER_POOL_LOOKASIDE_LISTS 32
#define PRCB_BUILD_DEBUG 1
#define PRCB_BUILD_UNIPROCESSOR 2
#define LDT_ENTRY ULONG
#define INITIAL_STALL_COUNT 100
#define DOUBLE_FAULT_STACK_SIZE KERNEL_STACK_SIZE
#define IPI_APC 1
#define IPI_DPC 2
#define IPI_FREEZE 4
#define IPI_PACKET_READY 6
#define IPI_SYNCH_REQUEST 16

typedef struct _KPRCB KPRCB,*PKPRCB;
typedef struct _KPCR KPCR,*PKPCR;
typedef struct _KPROCESSOR_STATE
{
    CONTEXT ContextFrame;
    AlphaStartupState SpecialRegisters;
} KPROCESSOR_STATE,*PKPROCESSOR_STATE;
struct _KPRCB
{
    PKTHREAD CurrentThread;
    PKTHREAD NextThread;
    PKTHREAD IdleThread;
    ULONG Number;
    ULONG MHz;
    KPROCESSOR_STATE ProcessorState;
    union
    {
        KAFFINITY GroupSetMember;
        KAFFINITY SetMember;
    };
    KSPIN_LOCK PrcbLock;
    BOOLEAN DpcRoutineActive;
    ULONG ReadySummary;
    ULONG QueueIndex;
    LIST_ENTRY DispatcherReadyListHead[MAXIMUM_PRIORITY];
    SINGLE_LIST_ENTRY DeferredReadyListHead;
    LIST_ENTRY WaitListHead;
    KSPIN_LOCK WaitLock;
    KSPIN_LOCK_QUEUE LockQueue[LockQueueMaximumLock];
    KSPIN_LOCK_QUEUE TimerTableLockQueue[LOCK_QUEUE_TIMER_TABLE_LOCKS];
    PP_LOOKASIDE_LIST PPLookasideList[16];
    GENERAL_LOOKASIDE_POOL PPNPagedLookasideList[NUMBER_POOL_LOOKASIDE_LISTS];
    GENERAL_LOOKASIDE_POOL PPPagedLookasideList[NUMBER_POOL_LOOKASIDE_LISTS];
    LONG LookasideIrpFloat;

    /* Common DPC queues and timer bookkeeping; HAL owns interrupt delivery. */
    KDPC_DATA DpcData[2];
    PVOID DpcStack;
    LONG MaximumDpcQueueDepth;
    ULONG DpcRequestRate;
    ULONG MinimumDpcRate;
    union
    {
        volatile LONG DpcRequestSummary;
        SHORT DpcRequestSlot[2];
        struct
        {
            SHORT NormalDpcState;
            SHORT ThreadDpcState;
        };
        struct
        {
            ULONG DpcNormalProcessingActive:1;
            ULONG DpcNormalProcessingRequested:1;
            ULONG DpcNormalThreadSignal:1;
            ULONG DpcNormalTimerExpiration:1;
            ULONG DpcNormalDpcPresent:1;
            ULONG DpcNormalLocalInterrupt:1;
            ULONG DpcNormalPriorityAntiStarvation:1;
            ULONG DpcNormalSwapToDpcDelegate:1;
            ULONG DpcNormalSpare:8;
            ULONG DpcThreadActive:1;
            ULONG DpcThreadRequested:1;
            ULONG DpcThreadSpare:14;
        };
    };
    UCHAR ThreadDpcEnable;
    UCHAR QuantumEnd;
    UCHAR IdleSchedule;
    BOOLEAN Sleeping;
    ULONG64 TimerHand;
    ULONG64 TimerRequest;
    ULONG DpcLastCount;
    LONG DpcSetEventRequest;
    KEVENT DpcEvent;
    KDPC CallDpc;
    LONG ClockKeepAlive;
    LONG DpcWatchdogPeriodTicks;
    LONG DpcWatchdogCount;
    ULONG DpcTimeCount;
    ULONG DpcTimeLimitTicks;
    ULONG AdjustDpcThreshold;
    UCHAR SkipTick;
    KIRQL DebuggerSavedIRQL;
    UCHAR BuildType;
    PROCESSOR_POWER_STATE PowerState;

    /* Logical processor topology, independent of platform hart identifiers. */
    struct _KNODE *ParentNode;
    KAFFINITY MultiThreadProcessorSet;
    PKPRCB MultiThreadSetMaster;
    UCHAR Group;
    UCHAR GroupIndex;
    ULONG CoresPerPhysicalProcessor;
    ULONG LogicalProcessorsPerCore;
    PVOID SchedulerSubNode;
    union
    {
        ULONG TopologyId[5];
        struct
        {
            ULONG ProcessorId;
            ULONG CoreId;
            ULONG ModuleId;
            ULONG DieId;
            ULONG PackageId;
        };
    };
    KAFFINITY CoreProcessorSet;
    KAFFINITY ScanSiblingMask;
    KAFFINITY LLCMask;

    /* Counters consumed by the common scheduler, I/O manager and system queries. */
    ULONG KeSystemCalls;
    ULONG KeContextSwitches;
    ULONG KeAlignmentFixupCount;
    ULONG KeExceptionDispatchCount;
    ULONG KernelTime;
    ULONG UserTime;
    ULONG DpcTime;
    ULONG InterruptTime;
    ULONG InterruptCount;
    ULONG ClockInterrupts;
    ULONG DeviceInterrupts;
    volatile LONG MmPageFaultCount;
    volatile LONG MmCopyOnWriteCount;
    volatile LONG MmDemandZeroCount;
    volatile LONG MmTransitionCount;
    volatile LONG MmCacheTransitionCount;
    volatile LONG MmPageReadCount;
    volatile LONG MmPageReadIoCount;
    volatile LONG MmCacheReadCount;
    volatile LONG MmCacheIoCount;
    volatile LONG MmDirtyPagesWriteCount;
    volatile LONG MmDirtyWriteIoCount;
    volatile LONG MmMappedPagesWriteCount;
    volatile LONG MmMappedWriteIoCount;
    ULONG CcFastReadNoWait;
    ULONG CcFastReadWait;
    ULONG CcFastReadNotPossible;
    ULONG CcCopyReadNoWait;
    ULONG CcCopyReadWait;
    ULONG CcCopyReadNoWaitMiss;
    KEVENT DpcGate;
    PCONTEXT Context;
    volatile LONG IoReadOperationCount;
    volatile LONG IoWriteOperationCount;
    volatile LONG IoOtherOperationCount;
    LARGE_INTEGER IoReadTransferCount;
    LARGE_INTEGER IoWriteTransferCount;
    LARGE_INTEGER IoOtherTransferCount;

    /* Execution-time accounting in ReadTimeStampCounter units. */
    ULONG64 StartCycles;
    volatile ULONG64 CycleTime;

    /* Cross-processor requests and debugger freeze state. */
    volatile LONG RequestSummary;
    volatile ULONG IpiFrozen;
};


struct _KPCR
{
    AlphaBootPcr Boot;
    KIRQL CurrentIrql;
    UCHAR SoftwareInterrupts;
    UCHAR Reserved[6];
    PVOID PanicStack;
    PVOID KdVersionBlock;
    KPRCB Prcb;
};
typedef KPCR KIPCR, *PKIPCR;
typedef struct _KSPECIAL_REGISTERS
{
    ULONG64 Reserved[4];
} KSPECIAL_REGISTERS, *PKSPECIAL_REGISTERS;
#ifndef IPI_FROZEN_FLAG_ACTIVE
#define IPI_FROZEN_STATE_RUNNING       0
#define IPI_FROZEN_STATE_FROZEN        2
#define IPI_FROZEN_STATE_THAW          3
#define IPI_FROZEN_STATE_OWNER         4
#define IPI_FROZEN_STATE_TARGET_FREEZE 5
#define IPI_FROZEN_STATE_SAVING        6
#define IPI_FROZEN_FLAG_ACTIVE         0x20
#endif
#ifndef CONTEXT_UNWOUND_TO_CALL
#define CONTEXT_UNWOUND_TO_CALL        0x20000000
#endif
#ifndef CONTEXT_EXCEPTION_ACTIVE
#define CONTEXT_EXCEPTION_ACTIVE       0x08000000
#define CONTEXT_SERVICE_ACTIVE         0x10000000
#define CONTEXT_EXCEPTION_REQUEST      0x40000000
#define CONTEXT_EXCEPTION_REPORTING    0x80000000
#endif
#ifdef __cplusplus
extern "C" {
#endif
NTKERNELAPI PKPCR NTAPI KiAlphaGetPcr(VOID);
#ifdef __cplusplus
}
#endif
#define KeGetPcr() KiAlphaGetPcr()
#define KeGetCurrentPrcb() (&KeGetPcr()->Prcb)
