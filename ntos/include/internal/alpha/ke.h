/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Native Alpha internal processor access contracts
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */
#pragma once
#define KI_ARCH_DPC_REQUEST_STATE 1
#include <ndk/ketypes.h>
#include <internal/alpha/interrupt.h>

#define KI_ARCH_THREAD_HANDOFF_USES_RUNNING 1
#define KI_NO_EXCEPTION_FRAME
#define KI_EMULATED_USER_MACHINE 0
#define KI_EMULATED_USER_SYSTEM_DLL NULL
#define Ki386PerfEnd()
#define KeGetContextSwitches(Prcb) ((Prcb)->KeContextSwitches)
#define KiPrcbDpcTimeCount(Prcb) ((Prcb)->DpcTimeCount)
#define KiPrcbDpcTimeLimit(Prcb) ((Prcb)->DpcTimeLimitTicks)
#define KiPrcbDpcWatchdogCount(Prcb) ((Prcb)->DpcWatchdogCount)
#define KiPrcbDpcWatchdogPeriod(Prcb) ((Prcb)->DpcWatchdogPeriodTicks)
#define KiClockTickSuspended(Prcb) ((Prcb)->Sleeping != FALSE)
#define KiIsUserModeTrap(TrapFrame) (((TrapFrame)->Pal.Ps & 8) != 0)
#define KiQueryEffectiveProcessorMhz(Number) (KiProcessorBlock[(Number)]->MHz)
#define MI_IS_WRITE_ACCESS(FaultCode) (((FaultCode) & 0x2u) != 0)
#define MI_IS_INSTRUCTION_FETCH(FaultCode) (((FaultCode) & 0x10u) != 0)
#define KI_DPC_NORMAL_PROCESSING_REQUESTED 0x00000002L
#define KI_DPC_NORMAL_DPC_PRESENT          0x00000010L
#define KI_DPC_THREAD_ACTIVE               0x00010000L
#define KI_DPC_THREAD_REQUESTED            0x00020000L

#define KD_BREAKPOINT_TYPE ULONG
#define KD_BREAKPOINT_SIZE sizeof(ULONG)
#define KD_BREAKPOINT_VALUE 0x80

typedef struct _KI_SERVICE_EXCEPTION_STATE
{
    PKTHREAD Thread;
    PKTRAP_FRAME TrapFrame;
    BOOLEAN Active;
} KI_SERVICE_EXCEPTION_STATE, *PKI_SERVICE_EXCEPTION_STATE;

#ifdef __cplusplus
extern "C" {
#endif

extern NTKERNELAPI volatile KSYSTEM_TIME KeTickCount;
VOID NTAPI KeQueryTickCount(_Out_ PLARGE_INTEGER TickCount);

PKTHREAD NTAPI _KeGetCurrentThread(VOID);
VOID NTAPI KiRundownThread(PKTHREAD Thread);
VOID NTAPI KiAlphaPublishPcr(PKPCR Pcr);
VOID NTAPI KiAlphaInstallExceptionEntries(ULONG_PTR Gp);
int NTAPI KiAlphaCompleteTrap(PKTRAP_FRAME Frame);
PKEXCEPTION_FRAME NTAPI KiEnterServiceException(_In_ PKTHREAD Thread, _In_ PKTRAP_FRAME TrapFrame,
    _In_ PCONTEXT Context, _In_ KPROCESSOR_MODE PreviousMode, _In_opt_ PKEXCEPTION_FRAME ExceptionFrame,
    _Out_ PKI_SERVICE_EXCEPTION_STATE State);
VOID NTAPI KiAbortServiceException(_In_ PKTRAP_FRAME TrapFrame, _In_opt_ PKEXCEPTION_FRAME ExceptionFrame,
    _In_ PKI_SERVICE_EXCEPTION_STATE State);
VOID NTAPI KiLeaveServiceException(_In_ PKTHREAD Thread, _In_ PKTRAP_FRAME TrapFrame);
DECLSPEC_NORETURN VOID NTAPI KiExceptionExit(_In_ PKTRAP_FRAME TrapFrame, _In_opt_ PKEXCEPTION_FRAME ExceptionFrame);
VOID NTAPI KeTrapFrameToContext(PKTRAP_FRAME TrapFrame, PKEXCEPTION_FRAME ExceptionFrame, PCONTEXT Context);
VOID NTAPI KeContextToTrapFrame(PCONTEXT Context, PKEXCEPTION_FRAME ExceptionFrame,
    PKTRAP_FRAME TrapFrame, ULONG ContextFlags, KPROCESSOR_MODE PreviousMode);
NTSTATUS NTAPI KiContinueExtendedState(_In_ PCONTEXT Context, _In_ ULONG ContextFlags);

FORCEINLINE ULONG_PTR KeGetContextPc(PCONTEXT Context)
{
    return Context->Fir;
}

FORCEINLINE VOID KeSetContextPc(PCONTEXT Context, ULONG_PTR ProgramCounter)
{
    Context->Fir = ProgramCounter;
}

FORCEINLINE ULONG_PTR KeGetContextReturnRegister(PCONTEXT Context)
{
    return Context->IntV0;
}

FORCEINLINE VOID KeSetContextReturnRegister(PCONTEXT Context, ULONG_PTR ReturnValue)
{
    Context->IntV0 = ReturnValue;
}

FORCEINLINE ULONG_PTR KeGetContextStackRegister(PCONTEXT Context)
{
    return Context->IntSp;
}

FORCEINLINE ULONG_PTR KeGetContextFrameRegister(PCONTEXT Context)
{
    return Context->IntFp;
}

FORCEINLINE ULONG_PTR KeGetTrapFramePc(PKTRAP_FRAME TrapFrame)
{
    return TrapFrame->Context.Fir;
}

FORCEINLINE ULONG_PTR KeGetTrapFrameStackRegister(PKTRAP_FRAME TrapFrame)
{
    return TrapFrame->Context.IntSp;
}

FORCEINLINE ULONG_PTR KeGetTrapFrameFrameRegister(PKTRAP_FRAME TrapFrame)
{
    return TrapFrame->Context.IntFp;
}

FORCEINLINE BOOLEAN KeGetTrapFrameInterruptState(PKTRAP_FRAME TrapFrame)
{
    return (TrapFrame->Pal.Ps & 7) == 0;
}

FORCEINLINE PKTRAP_FRAME KeGetTrapFrame(PKTHREAD Thread)
{
    return Thread->TrapFrame;
}

FORCEINLINE PKEXCEPTION_FRAME KeGetExceptionFrame(PKTHREAD Thread)
{
    UNREFERENCED_PARAMETER(Thread);
    return NULL;
}

FORCEINLINE ULONG64 KiReadDirectoryTableBase(VOID)
{
    return (*(volatile ULONG64 *)(ULONG_PTR)UINT64_C(0xfffffffffffffff8) >> 32) << PAGE_SHIFT;
}

FORCEINLINE BOOLEAN KiIsDpcThreadActive(PKPRCB Prcb)
{
    return (Prcb->DpcRequestSummary & KI_DPC_THREAD_ACTIVE) != 0;
}

FORCEINLINE BOOLEAN KiIsDpcInterruptRequested(PKPRCB Prcb)
{
    return (Prcb->DpcRequestSummary & KI_DPC_NORMAL_PROCESSING_REQUESTED) != 0;
}

FORCEINLINE VOID KiSetDpcInterruptRequested(PKPRCB Prcb)
{
    InterlockedOr(&Prcb->DpcRequestSummary, KI_DPC_NORMAL_PROCESSING_REQUESTED);
}

FORCEINLINE VOID KiClearDpcInterruptRequested(PKPRCB Prcb)
{
    InterlockedAnd(&Prcb->DpcRequestSummary, ~KI_DPC_NORMAL_PROCESSING_REQUESTED);
}

FORCEINLINE VOID KiSetDpcPresent(PKPRCB Prcb)
{
    InterlockedOr(&Prcb->DpcRequestSummary, KI_DPC_NORMAL_DPC_PRESENT);
}

FORCEINLINE VOID KiClearDpcRequestState(PKPRCB Prcb)
{
    InterlockedAnd(&Prcb->DpcRequestSummary, ~(KI_DPC_NORMAL_PROCESSING_REQUESTED | KI_DPC_NORMAL_DPC_PRESENT));
}

FORCEINLINE BOOLEAN KiIsDpcThreadRequested(PKPRCB Prcb)
{
    return (Prcb->DpcRequestSummary & KI_DPC_THREAD_REQUESTED) != 0;
}

FORCEINLINE VOID KiSetDpcThreadActive(PKPRCB Prcb)
{
    InterlockedOr(&Prcb->DpcRequestSummary, KI_DPC_THREAD_ACTIVE);
}

FORCEINLINE VOID KiSetDpcThreadRequested(PKPRCB Prcb)
{
    InterlockedOr(&Prcb->DpcRequestSummary, KI_DPC_THREAD_REQUESTED);
}

FORCEINLINE VOID KiClearDpcThreadState(PKPRCB Prcb)
{
    InterlockedAnd(&Prcb->DpcRequestSummary, ~(KI_DPC_THREAD_ACTIVE | KI_DPC_THREAD_REQUESTED));
}

FORCEINLINE BOOLEAN _KeIsExecutingDpc(VOID)
{
    return KeGetCurrentPrcb()->DpcRoutineActive;
}

FORCEINLINE VOID NTAPI KeSweepICache(_In_opt_ PVOID BaseAddress, _In_ SIZE_T FlushSize)
{
    UNREFERENCED_PARAMETER(BaseAddress);
    UNREFERENCED_PARAMETER(FlushSize);
    __asm__ __volatile__("call_pal 0x86" ::: "memory");
}

FORCEINLINE VOID KiFreezeIfRequested(VOID)
{
}

#define KI_EMPTY_YIELD_STALL_NS 700
#define KiEmulationProcessorArchitecture(Process) PROCESSOR_ARCHITECTURE_ALPHA64
#define KiPrcbContext(Prcb) ((Prcb)->Context)
#define KI_PRCB_CPU_TYPE_OFFSET 0
#define KI_PRCB_VENDOR_STRING_OFFSET 0
#define KI_PRCB_CONTEXT_OFFSET 0
#define KI_DEBUGGER_DATA_FIELDS .PaeEnabled = FALSE
typedef BOOLEAN KI_INTERRUPT_STATE;
#define KiQueryProcessorCycles() ((ULONG64)ReadTimeStampCounter())
#define KiClockTimerInserted(DueTime) ((VOID)(DueTime))
#define KiRefreshProcessorRunTime(Prcb) ((VOID)(Prcb))
#define KiQueryClockTickBaseline(Counter, Remainder, Stopped) KiQueryClockCatchUpBaseline(Counter, Remainder, Stopped)
#define KiQueryClockStoppedTicks() (KdTimerDifference.QuadPart)

FORCEINLINE BOOLEAN KeDisableInterrupts(VOID)
{
    register ULONG64 Prev __asm__("$0");
    register ULONG64 NewIpl __asm__("$16") = 7;
    __asm__ __volatile__("call_pal 0x35" : "=r"(Prev), "+r"(NewIpl) :: "memory");
    return (BOOLEAN)((Prev & 7) < 7);
}

FORCEINLINE VOID KeRestoreInterrupts(BOOLEAN Enable)
{
    if (Enable)
    {
        register ULONG64 Prev __asm__("$0");
        register ULONG64 NewIpl __asm__("$16") = 0;
        __asm__ __volatile__("call_pal 0x35" : "=r"(Prev), "+r"(NewIpl) :: "memory");
    }
}

FORCEINLINE ULONG_PTR KeGetContextServiceArgument3(_In_ PCONTEXT Context)
{
    return (ULONG_PTR)Context->IntA2;
}

FORCEINLINE ULONG_PTR KeGetContextServiceArgument4(_In_ PCONTEXT Context)
{
    return (ULONG_PTR)Context->IntA3;
}

FORCEINLINE VOID KeSetContextFrameRegister(_Inout_ PCONTEXT Context, _In_ ULONG_PTR Frame)
{
    Context->IntFp = (ULONG64)Frame;
}

NTHALAPI NTSTATUS NTAPI HalAllocateAdapterChannel(
    _In_ PADAPTER_OBJECT AdapterObject,
    _In_ PWAIT_CONTEXT_BLOCK Wcb,
    _In_ ULONG NumberOfMapRegisters,
    _In_ PDRIVER_CONTROL ExecutionRoutine);

#ifdef __cplusplus
}
#endif
