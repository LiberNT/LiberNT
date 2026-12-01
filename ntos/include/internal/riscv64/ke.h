/*
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF
 */

/* ReactOS RV64 kernel-private interfaces. */
#pragma once

#define KI_EMULATED_USER_MACHINE IMAGE_FILE_MACHINE_AMD64
#define KI_EMPTY_YIELD_STALL_NS 700
#define KI_EMULATED_USER_SYSTEM_DLL L"\\SystemRoot\\SystemAMD64\\ntdll.dll"
#define KiEmulationProcessorArchitecture(Process) PROCESSOR_ARCHITECTURE_INTEL

/* Native assembly entry used by KD to recognize user callback transitions. */
#define KI_USER_MODE_CALLBACK_ENTRY KiRiscvCallUserMode
#define KiArchCallUserMode(Frame, Result, ResultLength) KiRiscvCallUserMode((Frame), (Result), (ResultLength))
#define KiArchIdleLoopPollsForWork() FALSE
#define KiArchSystemDllSListMarkersPresent(End, Fault, Resume) \
    ((VOID)(End), (VOID)(Fault), (VOID)(Resume), TRUE)

NTSTATUS
NTAPI
KiRiscvCallUserMode(
    _In_ PKTRAP_FRAME Frame,
    _Out_ PVOID *OutputBuffer,
    _Out_ PULONG OutputLength);

#define KI_CORE_PARKING

#define KiPrcbTimerTableLockQueue(Prcb, Index) (&(Prcb)->TimerTableLockQueue[(Index)])

/* The switch backend completes the outgoing-thread handoff on the new stack. */
#define KI_ARCH_THREAD_HANDOFF_USES_RUNNING 1

/* Software synchronization priority, below the clock and IPI levels. */
#define SYNCH_LEVEL 12

#define RISCV_SSTATUS_SIE  (1ULL << 1)
#define RISCV_SSTATUS_SPIE (1ULL << 5)
#define RISCV_SSTATUS_SPP  (1ULL << 8)
#define RISCV_SSTATUS_SUM  (1ULL << 18)
#define RISCV_SSTATUS_MXR  (1ULL << 19)
#define RISCV_SSTATUS_FS   (3ULL << 13)
#define RISCV_SSTATUS_VS   (3ULL << 9)
#define RISCV_SSTATUS_VS_OFF     (0ULL << 9)
#define RISCV_SSTATUS_VS_INITIAL (1ULL << 9)
#define RISCV_SSTATUS_VS_CLEAN   (2ULL << 9)
#define RISCV_SSTATUS_VS_DIRTY   (3ULL << 9)
#define RISCV_SSTATUS_UXL64 (2ULL << 32)
/* NT currently permits supervisor data access to probed user buffers. User
 * contexts cannot supply these CSRs, enable MXR, or select supervisor mode. */
#define RISCV_USER_SSTATUS (RISCV_SSTATUS_UXL64 | RISCV_SSTATUS_FS | RISCV_SSTATUS_SUM | RISCV_SSTATUS_SPIE)
#define RISCV_SENVCFG_CBIE_FLUSH (1ULL << 4)
#define RISCV_SENVCFG_CBCFE      (1ULL << 6)
#define RISCV_SENVCFG_CBZE       (1ULL << 7)
#define RISCV_SCOUNTEREN_TM      (1ULL << 1)
#define KI_RISCV_QPC_BYPASS_ENABLED 0x0001
#define RISCV_SIE_SSIE     (1ULL << 1)
#define RISCV_SIE_STIE     (1ULL << 5)
#define RISCV_SIE_SEIE     (1ULL << 9)
#define RISCV_SIE_LCOFIE   (1ULL << 13)

NTHALAPI ULONG NTAPI HalpRiscvClaimPlicInterrupt(VOID);
NTHALAPI VOID NTAPI HalpRiscvCompletePlicInterrupt(_In_ ULONG Source);

#define KeGetContextSwitches(Prcb) ((Prcb)->KeContextSwitches)
/* TODO: measure each hart's cycle counter against the time CSR (Zicntr)
 * where firmware grants S-mode cycle access; until then report Prcb->MHz. */
#define KiQueryEffectiveProcessorMhz(Number) (KiProcessorBlock[(Number)]->MHz)
#define Ki386PerfEnd()

/* Current page table root, as recorded in a crash dump header. */
FORCEINLINE
ULONG64
KiReadDirectoryTableBase(VOID)
{
    ULONG64 Satp;

    __asm__ __volatile__("csrr %0, satp" : "=r"(Satp));
    return (Satp & RISCV64_LOADER_SATP_PPN_MASK) << PAGE_SHIFT;
}

/* A CONTEXT carries no sstatus; kernel code runs in the upper Sv39 half. */
#define KiGetContextPreviousMode(Context) \
    (((LONG64)(Context)->Pc < 0) ? KernelMode : UserMode)

/* RV64GC permits halfword instruction boundaries. Use C.EBREAK so inserting
 * a software breakpoint cannot overwrite the next compressed instruction.
 * This encoding does not define or enable a RISC-V KD wire protocol. */
#define KD_BREAKPOINT_TYPE        USHORT
#define KD_BREAKPOINT_SIZE        sizeof(USHORT)
#define KD_BREAKPOINT_VALUE       0x9002
#define KD_ASSERT_BREAKPOINT_SIZE KD_BREAKPOINT_SIZE

FORCEINLINE
BOOLEAN
KeDisableInterrupts(VOID)
{
    ULONG_PTR Status;

    /* Read and clear SIE atomically; preserve the other supervisor state. */
    __asm__ __volatile__("csrrci %0, sstatus, 2" : "=r"(Status) :: "memory");
    return (Status & 2) != 0;
}

FORCEINLINE
VOID
KeRestoreInterrupts(BOOLEAN WereEnabled)
{
    if (WereEnabled)
        _enable();
    else
        _disable();
}

FORCEINLINE
VOID
KeInvalidateTlbEntry(_In_ PVOID Address)
{
    /* Local leaf mapping, all ASIDs including global entries. A hierarchy
     * change needs an all-address fence; other harts need a shootdown. */
    __asm__ __volatile__("sfence.vma %0, zero" :: "r"(Address) : "memory");
}

FORCEINLINE
ULONG_PTR
KeGetContextPc(_In_ PCONTEXT Context)
{
    return Context->Pc;
}

FORCEINLINE
VOID
KeSetContextPc(_Inout_ PCONTEXT Context, _In_ ULONG_PTR ProgramCounter)
{
    Context->Pc = ProgramCounter;
}

FORCEINLINE
ULONG_PTR
KeGetContextReturnRegister(_In_ PCONTEXT Context)
{
    return Context->A0;
}

FORCEINLINE
VOID
KeSetContextReturnRegister(_Inout_ PCONTEXT Context, _In_ ULONG_PTR ReturnValue)
{
    Context->A0 = ReturnValue;
}

FORCEINLINE
ULONG_PTR
KeGetContextServiceArgument3(_In_ PCONTEXT Context)
{
    return Context->A3;
}

FORCEINLINE
ULONG_PTR
KeGetContextServiceArgument4(_In_ PCONTEXT Context)
{
    return Context->A4;
}

FORCEINLINE
ULONG_PTR
KeGetContextStackRegister(_In_ PCONTEXT Context)
{
    return Context->Sp;
}

/* s0 is the psABI frame pointer: [fp-8] = saved ra, [fp-16] = saved fp. */
FORCEINLINE
ULONG_PTR
KeGetContextFrameRegister(_In_ PCONTEXT Context)
{
    return Context->S0;
}

FORCEINLINE
VOID
KeSetContextFrameRegister(_Inout_ PCONTEXT Context, _In_ ULONG_PTR Frame)
{
    Context->S0 = Frame;
}

FORCEINLINE
ULONG_PTR
KeGetTrapFrameStackRegister(_In_ PKTRAP_FRAME TrapFrame)
{
    return TrapFrame->Context.Sp;
}

FORCEINLINE
ULONG_PTR
KeGetTrapFrameFrameRegister(_In_ PKTRAP_FRAME TrapFrame)
{
    return TrapFrame->Context.S0;
}

/* Boot-hart processor identification, filled from the device tree
 * and the SBI base extension. KeFeatureBits stays zero. */
#define KI_RISCV_FEATURE_ZICBOM      0x00000001
#define KI_RISCV_FEATURE_ZICBOZ      0x00000002
#define KI_RISCV_FEATURE_ZICBOP      0x00000004
#define KI_RISCV_FEATURE_ZIHINTPAUSE 0x00000008
#define KI_RISCV_FEATURE_ZICNTR      0x00000010
#define KI_RISCV_FEATURE_ZBA         0x00000020
#define KI_RISCV_FEATURE_ZBB         0x00000040
#define KI_RISCV_FEATURE_ZBS         0x00000080
#define KI_RISCV_FEATURE_SSTC        0x00000100
#define KI_RISCV_FEATURE_SVADU       0x00000200
#define KI_RISCV_FEATURE_SVPBMT      0x00000400
#define KI_RISCV_FEATURE_SVNAPOT     0x00000800
#define KI_RISCV_FEATURE_SVINVAL     0x00001000
#define KI_RISCV_FEATURE_V           0x00002000
#define KI_RISCV_FEATURE_H           0x00004000
#define KI_RISCV_FEATURE_SSCOFPMF    0x00008000
#define KI_RISCV_FEATURE_ZBC         0x00010000
#define KI_RISCV_FEATURE_ZICOND      0x00020000
#define KI_RISCV_FEATURE_ZFA         0x00040000
#define KI_RISCV_FEATURE_ZACAS       0x00080000
#define KI_RISCV_FEATURE_ZABHA       0x00100000
#define KI_RISCV_FEATURE_ZVBB        0x00200000
#define KI_RISCV_FEATURE_ZVBC        0x00400000
#define KI_RISCV_FEATURE_ZVKNED      0x00800000
#define KI_RISCV_FEATURE_ZVKNHA      0x01000000
#define KI_RISCV_FEATURE_ZVFHMIN     0x02000000
#define KI_RISCV_FEATURE_ZKND        0x04000000
#define KI_RISCV_FEATURE_ZICCLSM     0x08000000

#define KI_RISCV_EXTENSION_LIST_SIZE 512

typedef struct _KI_RISCV_PROCESSOR_FEATURES
{
    BOOLEAN Valid;
    CHAR IsaBase[16];
    CHAR MmuType[16];
    CHAR Compatible[32];
    ULONG Flags;
    ULONG CbomBlockSize;
    ULONG CbozBlockSize;
    ULONG CbopBlockSize;
    ULONG SbiSpecVersion;
    ULONG_PTR SbiImplId;
    ULONG_PTR SbiImplVersion;
    ULONG_PTR MachineVendorId;
    ULONG_PTR MachineArchId;
    ULONG_PTR MachineImplId;
    ULONG64 TimebaseFrequency;
    ULONG64 HartId;
    /* Space-separated extension names as advertised by firmware. */
    CHAR Extensions[KI_RISCV_EXTENSION_LIST_SIZE];
} KI_RISCV_PROCESSOR_FEATURES, *PKI_RISCV_PROCESSOR_FEATURES;

/* Kernel-local SBI call result; the HAL keeps its own copy of this ABI. */
typedef struct _KI_RISCV_SBI_RETURN
{
    LONG_PTR Error;
    ULONG_PTR Value;
} KI_RISCV_SBI_RETURN;

/* Architecture entry/context code must implement these; do not infer a frame
 * address by subtracting another architecture's layout from InitialStack. */
#ifdef __cplusplus
extern "C" {
#endif
BOOLEAN NTAPI KiRiscvInitializeBootPcr(_Out_ PKPCR Pcr, _In_ PKTHREAD Thread, _In_ ULONG_PTR HartId, _In_ PVOID DpcStack);
DECLSPEC_NORETURN VOID NTAPI KiRiscvSystemStartup(_Inout_ PLOADER_PARAMETER_BLOCK LoaderBlock);
VOID NTAPI KiRiscvSetInterruptEnabled(_In_ ULONG_PTR Mask, _In_ BOOLEAN Enable);
VOID NTAPI KiRiscvRequestSoftwareInterrupt(_In_ KIRQL Irql);
VOID NTAPI KiRiscvClearSoftwareInterrupt(_In_ KIRQL Irql);
VOID NTAPI KiRiscvSendSoftwareInterrupt(_In_ KAFFINITY TargetSet, _In_ KIRQL Irql);
BOOLEAN NTAPI KiRiscvInitializeTrapVector(VOID);
KI_RISCV_SBI_RETURN NTAPI KiRiscvSbiCall(_In_ ULONG_PTR Extension, _In_ ULONG_PTR Function, _In_ ULONG_PTR Argument0, _In_ ULONG_PTR Argument1, _In_ ULONG_PTR Argument2);
VOID NTAPI KiRiscvConsoleInitialize(_In_ PLOADER_PARAMETER_BLOCK LoaderBlock);
BOOLEAN NTAPI KiRiscvConsoleReady(VOID);
ULONG NTAPI KiRiscvConsoleInterface(VOID);
VOID NTAPI KiRiscvConsolePutByte(_In_ UCHAR Byte);
VOID NTAPI KiRiscvConsoleWrite(_In_reads_bytes_(Length) PCCH Buffer, _In_ SIZE_T Length);
BOOLEAN NTAPI KiRiscvConsoleGetByte(_Out_ PUCHAR Byte);
VOID NTAPI KiRiscvIdentifyProcessor(_In_ PLOADER_PARAMETER_BLOCK LoaderBlock);
VOID NTAPI KiRiscvReportProcessorFeatures(VOID);
VOID NTAPI KiRiscvSaveProcessorClock(_In_ PKPRCB Prcb);
ULONG64 NTAPI KiRiscvQueryProcessorCycles(VOID);
extern ULONG64 KiRiscvVectorLength;
VOID NTAPI KiRiscvInitializeVector(VOID);
PVOID NTAPI KiRiscvInitializeVectorArea(_Inout_ PKTHREAD Thread, _In_ PVOID StackTop);
ULONG64 NTAPI KiRiscvReadVectorStatus(VOID);
VOID NTAPI KiRiscvSaveVectorState(_In_ PKTHREAD Thread);
VOID NTAPI KiRiscvRestoreVectorState(_In_ PKTHREAD Thread);
VOID NTAPI KiRiscvSynchronizeInstructionStream(_In_ PKTHREAD Thread);
BOOLEAN NTAPI KiRiscvHandleVectorFirstUse(_Inout_ PKTRAP_FRAME TrapFrame);
VOID NTAPI KiRiscvRundownVectorState(_In_ PKTHREAD Thread);
struct _FDT;
VOID NTAPI KiRiscvCaptureCacheTopology(_In_ const struct _FDT *Fdt, _In_ ULONG Cpus);
ULONG NTAPI KiRiscvQueryFeatureFlags(VOID);
VOID NTAPI KiRiscvEnableUserCacheBlockOperations(VOID);
VOID NTAPI KiRiscvEnableUserTimeCounter(VOID);
VOID NTAPI KiRiscvSynchronizeInterruptMask(VOID);
#define KI_RISCV_FENCE_TLB      0x00000001L
#define KI_RISCV_FENCE_ICACHE   0x00000002L
#define KI_RISCV_FENCE_SLEEPING ((LONG)0x80000000L)
KAFFINITY NTAPI KiRiscvDeferSleepingFences(_In_ KAFFINITY Targets, _In_ LONG Request);
ULONG NTAPI KiRiscvQueryCacheBlockSize(VOID);
ULONG NTAPI KiRiscvQueryLargestCacheLine(VOID);
BOOLEAN NTAPI KiRiscvIsPhysicalCached(_In_ ULONG64 PhysicalAddress);
BOOLEAN NTAPI KiRiscvFlushDmaRange(_In_ ULONG64 PhysicalAddress, _In_ SIZE_T Length, _In_ BOOLEAN Invalidate);
extern KI_RISCV_PROCESSOR_FEATURES KiRiscvProcessorFeatures;
DECLSPEC_NORETURN VOID NTAPI KiRiscvTrapEntry(VOID);
DECLSPEC_NORETURN VOID NTAPI KiRiscvTrapStop(_In_ PKTRAP_FRAME TrapFrame);
VOID NTAPI KiRiscvTrapHandler(_Inout_ PKTRAP_FRAME TrapFrame);
VOID NTAPI KiRiscvInterruptDispatch(_Inout_ PKTRAP_FRAME TrapFrame);
BOOLEAN NTAPI KiRiscvAllocateInterruptTable(_In_ ULONG Number);
VOID NTAPI KiRiscvJoinSchedulerSubNode(_In_ PKPRCB Prcb);
PKINTERRUPT NTAPI KiRiscvQueryInterrupt(_In_ ULONG Source);
ULONG NTAPI KiRiscvQueryInterruptLimit(VOID);
/* Clock ISR exported by hal.dll (hal.spec, -arch=riscv64): rearms the
 * supervisor timer deadline and calls KeUpdateSystemTime at CLOCK_LEVEL. */
NTHALAPI VOID NTAPI HalpRiscvClockInterrupt(_In_ PKTRAP_FRAME TrapFrame);
NTHALAPI VOID NTAPI HalpRiscvProfileInterrupt(_In_ PKTRAP_FRAME TrapFrame);
NTHALAPI VOID NTAPI HalpRiscvSuspendClockTick(VOID);
NTHALAPI ULONG NTAPI HalpRiscvResumeClockTick(VOID);
NTHALAPI ULONG NTAPI HalpRiscvQuerySuspendedClockTicks(_In_ ULONG Number);
DECLSPEC_NORETURN VOID NTAPI KiRiscvUnimplemented(_In_ const CHAR *Routine);
ULONG NTAPI KeGetCurrentProcessorNumber(VOID);
PKTRAP_FRAME NTAPI KeGetTrapFrame(_In_ PKTHREAD Thread);
PKEXCEPTION_FRAME NTAPI KeGetExceptionFrame(_In_ PKTHREAD Thread);
ULONG_PTR NTAPI KeGetTrapFramePc(_In_ PKTRAP_FRAME TrapFrame);
BOOLEAN NTAPI KeGetTrapFrameInterruptState(_In_ PKTRAP_FRAME TrapFrame);
BOOLEAN NTAPI KiUserTrap(_In_ PKTRAP_FRAME TrapFrame);
#define KiIsUserModeTrap(TrapFrame) KiUserTrap(TrapFrame)

/* The trap frame holds every register: nothing lives in an exception frame. */
#define KI_NO_EXCEPTION_FRAME

/* Without a 128-bit compare-exchange, user-mode SList pops run under a lock:
 * ntdll has no pop sequence for the fault handler to roll back. */
#define KI_USER_SLIST_POP_NO_ROLLBACK
VOID NTAPI KiRundownThread(_In_ PKTHREAD Thread);
BOOLEAN NTAPI KiSwapContextResume(_In_ BOOLEAN ApcBypass, _In_ PKTHREAD OldThread, _In_ PKTHREAD NewThread);
VOID NTAPI KiRetireDpcListInDpcStack(_In_ PKPRCB Prcb, _In_ PVOID DpcStack);
DECLSPEC_NORETURN VOID NTAPI KiThreadStartup(VOID);
VOID NTAPI KeFlushProcessTb(VOID);
VOID NTAPI KeSweepICache(_In_opt_ PVOID BaseAddress, _In_ SIZE_T FlushSize);
NTSTATUS NTAPI KiRiscvCopyFromUser(PVOID Destination, const VOID *Source, SIZE_T Length);
NTSTATUS NTAPI KiRiscvCopyToUser(PVOID Destination, const VOID *Source, SIZE_T Length);
BOOLEAN NTAPI KiRiscvFixupUserCopy(PKTRAP_FRAME Frame, NTSTATUS Status);
NTSTATUS NTAPI KiRiscvReadMemory(PVOID Destination, const VOID *Source, SIZE_T Length);
NTSTATUS NTAPI KiRiscvReadCurrentProcess(PVOID Source, PVOID Destination, SIZE_T Length, PSIZE_T Returned);
DECLSPEC_NORETURN VOID NTAPI KiRiscvRestoreTrapFrame(PKTRAP_FRAME Frame);
DECLSPEC_NORETURN VOID NTAPI KiRiscvReturnToUser(PKTRAP_FRAME Frame);
DECLSPEC_NORETURN VOID NTAPI KiRiscvServiceExit(PKTRAP_FRAME Frame);
DECLSPEC_NORETURN VOID NTAPI KiRiscvStartUserThread(VOID);
DECLSPEC_NORETURN VOID KiExceptionExit(PKTRAP_FRAME TrapFrame, PKEXCEPTION_FRAME ExceptionFrame);
DECLSPEC_NORETURN VOID NTAPI KiRiscvSystemService(PKTRAP_FRAME Frame);
#ifdef __cplusplus
}
#endif

C_ASSERT(FIELD_OFFSET(KPCR, Prcb.CurrentThread) < 2048);

FORCEINLINE
PKTHREAD
_KeGetCurrentThread(VOID)
{
    PKTHREAD Thread;

    __asm__ __volatile__("ld %0, %1(gp)"
                         : "=r"(Thread)
                         : "i"(FIELD_OFFSET(KPCR, Prcb.CurrentThread))
                         : "memory");
    return Thread;
}

FORCEINLINE
KIRQL
KiRiscvGetCurrentIrql(VOID)
{
    ULONG_PTR Irql;

    __asm__ __volatile__("lbu %0, %1(gp)"
                         : "=r"(Irql)
                         : "i"(FIELD_OFFSET(KPCR, CurrentIrql))
                         : "memory");
    return (KIRQL)Irql;
}

FORCEINLINE
VOID
KiRiscvSetCurrentIrql(_In_ KIRQL Irql)
{
    __asm__ __volatile__("sb %0, %1(gp)"
                         :
                         : "r"((ULONG_PTR)Irql), "i"(FIELD_OFFSET(KPCR, CurrentIrql))
                         : "memory");
}

#define KeGetCurrentIrql KiRiscvGetCurrentIrql

FORCEINLINE
PKTRAP_FRAME
KiGetLinkedTrapFrame(
    _In_ PKTRAP_FRAME TrapFrame)
{
    return TrapFrame->PreviousTrapFrame;
}

/* System services that raise or continue unlink the service trap frame on
 * the way out; the trap frame holds every register, so nothing else is saved. */
typedef struct _KI_SERVICE_EXCEPTION_STATE
{
    UCHAR Reserved;
} KI_SERVICE_EXCEPTION_STATE, *PKI_SERVICE_EXCEPTION_STATE;

FORCEINLINE
PKEXCEPTION_FRAME
KiEnterServiceException(
    _In_ PKTHREAD Thread,
    _In_ PKTRAP_FRAME TrapFrame,
    _In_ PCONTEXT Context,
    _In_ KPROCESSOR_MODE PreviousMode,
    _In_opt_ PKEXCEPTION_FRAME ExceptionFrame,
    _Out_ PKI_SERVICE_EXCEPTION_STATE State)
{
    UNREFERENCED_PARAMETER(Context);
    UNREFERENCED_PARAMETER(PreviousMode);
    UNREFERENCED_PARAMETER(State);
    UNREFERENCED_PARAMETER(Thread);
    UNREFERENCED_PARAMETER(TrapFrame);
    return ExceptionFrame;
}

FORCEINLINE
VOID
KiAbortServiceException(
    _In_ PKTRAP_FRAME TrapFrame,
    _In_opt_ PKEXCEPTION_FRAME ExceptionFrame,
    _In_ PKI_SERVICE_EXCEPTION_STATE State)
{
    UNREFERENCED_PARAMETER(TrapFrame);
    UNREFERENCED_PARAMETER(ExceptionFrame);
    UNREFERENCED_PARAMETER(State);
}

FORCEINLINE
VOID
KiLeaveServiceException(
    _In_ PKTHREAD Thread,
    _In_ PKTRAP_FRAME TrapFrame,
    _In_ PKI_SERVICE_EXCEPTION_STATE State)
{
    UNREFERENCED_PARAMETER(State);
    Thread->TrapFrame = KiGetLinkedTrapFrame(TrapFrame);
}

FORCEINLINE
BOOLEAN
_KeIsExecutingDpc(VOID)
{
    BOOLEAN Enabled = KeDisableInterrupts();
    BOOLEAN Active = KeGetCurrentPrcb()->DpcRoutineActive;

    /* As above: a migration between the PCR lookup and the flag load would
     * report another processor's DPC state to an ordinary thread. */
    KeRestoreInterrupts(Enabled);
    return Active;
}

#define KI_DPC_NORMAL_PROCESSING_REQUESTED 0x00000002L
#define KI_DPC_NORMAL_DPC_PRESENT          0x00000010L
#define KI_DPC_THREAD_ACTIVE               0x00010000L
#define KI_DPC_THREAD_REQUESTED            0x00020000L

#define KI_ARCH_DPC_REQUEST_STATE

FORCEINLINE
BOOLEAN
KiIsDpcInterruptRequested(
    _In_ PKPRCB Prcb)
{
    return (Prcb->DpcRequestSummary & KI_DPC_NORMAL_PROCESSING_REQUESTED) != 0;
}

FORCEINLINE
VOID
KiSetDpcInterruptRequested(
    _Inout_ PKPRCB Prcb)
{
    InterlockedOr(&Prcb->DpcRequestSummary, KI_DPC_NORMAL_PROCESSING_REQUESTED);
}

FORCEINLINE
VOID
KiClearDpcInterruptRequested(
    _Inout_ PKPRCB Prcb)
{
    InterlockedAnd(&Prcb->DpcRequestSummary, ~KI_DPC_NORMAL_PROCESSING_REQUESTED);
}

FORCEINLINE
VOID
KiSetDpcPresent(
    _Inout_ PKPRCB Prcb)
{
    InterlockedOr(&Prcb->DpcRequestSummary, KI_DPC_NORMAL_DPC_PRESENT);
}

FORCEINLINE
VOID
KiClearDpcRequestState(
    _Inout_ PKPRCB Prcb)
{
    InterlockedAnd(&Prcb->DpcRequestSummary, ~(KI_DPC_NORMAL_PROCESSING_REQUESTED | KI_DPC_NORMAL_DPC_PRESENT));
}

FORCEINLINE
BOOLEAN
KiIsDpcThreadActive(
    _In_ PKPRCB Prcb)
{
    return (Prcb->DpcRequestSummary & KI_DPC_THREAD_ACTIVE) != 0;
}

FORCEINLINE
BOOLEAN
KiIsDpcThreadRequested(
    _In_ PKPRCB Prcb)
{
    return (Prcb->DpcRequestSummary & KI_DPC_THREAD_REQUESTED) != 0;
}

FORCEINLINE
VOID
KiSetDpcThreadActive(
    _Inout_ PKPRCB Prcb)
{
    InterlockedOr(&Prcb->DpcRequestSummary, KI_DPC_THREAD_ACTIVE);
}

FORCEINLINE
VOID
KiSetDpcThreadRequested(
    _Inout_ PKPRCB Prcb)
{
    InterlockedOr(&Prcb->DpcRequestSummary, KI_DPC_THREAD_REQUESTED);
}

FORCEINLINE
VOID
KiClearDpcThreadState(
    _Inout_ PKPRCB Prcb)
{
    InterlockedAnd(&Prcb->DpcRequestSummary, ~(KI_DPC_THREAD_ACTIVE | KI_DPC_THREAD_REQUESTED));
}

#define KiPrcbDpcTimeCount(Prcb) ((Prcb)->DpcTimeCount)
#define KiPrcbDpcTimeLimit(Prcb) ((Prcb)->DpcTimeLimitTicks)
#define KiPrcbDpcWatchdogCount(Prcb) ((Prcb)->DpcWatchdogCount)
#define KiPrcbDpcWatchdogPeriod(Prcb) ((Prcb)->DpcWatchdogPeriodTicks)
extern PCONTEXT KiProcessorContext[MAXIMUM_PROCESSORS];
#define KiPrcbContext(Prcb) (KiProcessorContext[(Prcb)->Number])
/* TODO: this processor block has no type, vendor or context fields, so the debugger data names none */
#define KI_PRCB_CPU_TYPE_OFFSET 0
#define KI_PRCB_VENDOR_STRING_OFFSET 0
#define KI_PRCB_CONTEXT_OFFSET 0
#define KI_DEBUGGER_DATA_FIELDS .PaeEnabled = FALSE
#define KiQueryProcessorCycles() KiRiscvQueryProcessorCycles()
#define KiClockTickSuspended(Prcb) ((Prcb)->Sleeping != FALSE)
#define KiClockTimerInserted(DueTime) ((VOID)(DueTime))
#define KiRefreshProcessorRunTime(Prcb) KiRiscvRefreshProcessorRunTime(Prcb)
#define KiQueryClockTickBaseline(Counter, Remainder, Stopped) KiQueryClockCatchUpBaseline(Counter, Remainder, Stopped)
#define KiQueryClockStoppedTicks() (KdTimerDifference.QuadPart)

#ifdef __cplusplus
extern "C" {
#endif
VOID NTAPI KiRiscvInitializePcr(PKPCR Pcr, PKTHREAD Thread, ULONG_PTR HartId,
                              ULONG Number, PVOID DpcStack, PVOID PanicStack);
VOID NTAPI KiRiscvRefreshProcessorRunTime(_In_ PKPRCB Prcb);
NTHALAPI BOOLEAN NTAPI HalpRiscvQueryProcessorHartId(ULONG Number, PULONG_PTR HartId);
NTHALAPI VOID NTAPI HalpRiscvAbandonProcessor(ULONG Number);
NTHALAPI VOID NTAPI HalpRiscvRemoteFence(KAFFINITY Targets, PVOID Address, SIZE_T Size, BOOLEAN Instruction);
VOID NTAPI KiIpiSendTbFlush(KAFFINITY Targets, PVOID Address, ULONG Pages);
VOID NTAPI KiIpiProcessRequests(VOID);
NTHALAPI NTSTATUS NTAPI HalAllocateAdapterChannel(PADAPTER_OBJECT AdapterObject, PWAIT_CONTEXT_BLOCK Wcb,
                                                  ULONG NumberOfMapRegisters, PDRIVER_CONTROL ExecutionRoutine);
BOOLEAN KiProcessorFreezeHandler(PKTRAP_FRAME TrapFrame, PKEXCEPTION_FRAME ExceptionFrame);
VOID NTAPI KiFreezeIfRequested(VOID);
#ifdef __cplusplus
}
#endif
