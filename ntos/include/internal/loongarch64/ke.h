/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0 (https://spdx.org/licenses/GPL-3.0)
 * PURPOSE:     LoongArch64 kernel-private processor interfaces
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#define KI_DEBUGGER_DATA_FIELDS .PaeEnabled = FALSE
#define KI_EMULATED_USER_MACHINE IMAGE_FILE_MACHINE_AMD64
#define KI_EMULATED_USER_SYSTEM_DLL L"\\SystemRoot\\SystemAMD64\\ntdll.dll"
#define KiEmulationProcessorArchitecture(Process) ((VOID)(Process), PROCESSOR_ARCHITECTURE_INTEL)
#define KI_EMPTY_YIELD_STALL_NS 700
#define KI_ARCH_THREAD_HANDOFF_USES_RUNNING 1
#define KiArchSystemDllSListMarkersPresent(End, Fault, Resume) \
    ((VOID)(End), (VOID)(Fault), (VOID)(Resume), TRUE)

#define KI_LA_CSR_CRMD 0x0
#define KI_LA_CSR_PRMD 0x1
#define KI_LA_CSR_EUEN 0x2
#define KI_LA_CSR_ECFG 0x4
#define KI_LA_CSR_ESTAT 0x5
#define KI_LA_CSR_ERA 0x6
#define KI_LA_CSR_BADV 0x7
#define KI_LA_CSR_BADI 0x8
#define KI_LA_CSR_EENTRY 0xC
#define KI_LA_CSR_ASID 0x18
#define KI_LA_CSR_PGDL 0x19
#define KI_LA_CSR_PGDH 0x1A
#define KI_LA_CSR_TCFG 0x41
#define KI_LA_CSR_TVAL 0x42
#define KI_LA_CSR_TICLR 0x44
#define KI_LA_CRMD_PLV 3UL
#define KI_LA_CRMD_IE 4UL
#define KI_LA_PRMD_PPLV 3UL
#define KI_LA_PRMD_PIE 4UL
#define KI_LA_EUEN_FPE 1UL
#define KI_LA_ASID_MASK 0x3FFUL
#define KI_LA_ESTAT_ECODE(Estat) (((Estat) >> 16) & 0x3F)
#define KI_LA_ESTAT_ESUBCODE(Estat) (((Estat) >> 22) & 0x1FF)
#define KI_LA_INT_SWI0 0x0001UL
#define KI_LA_INT_SWI1 0x0002UL
#define KI_LA_INT_HWI 0x03FCUL
#define KI_LA_INT_PMI 0x0400UL
#define KI_LA_INT_TI 0x0800UL
#define KI_LA_INT_IPI 0x1000UL
#define KI_LA_INT_MASK 0x1FFFUL
#define KI_LA_ECODE_INT 0x00
#define KI_LA_ECODE_PIL 0x01
#define KI_LA_ECODE_PIS 0x02
#define KI_LA_ECODE_PIF 0x03
#define KI_LA_ECODE_PME 0x04
#define KI_LA_ECODE_PNR 0x05
#define KI_LA_ECODE_PNX 0x06
#define KI_LA_ECODE_PPI 0x07
#define KI_LA_ECODE_ADE 0x08
#define KI_LA_ECODE_ALE 0x09
#define KI_LA_ECODE_BCE 0x0A
#define KI_LA_ECODE_SYS 0x0B
#define KI_LA_ECODE_BRK 0x0C
#define KI_LA_ECODE_INE 0x0D
#define KI_LA_ECODE_IPE 0x0E
#define KI_LA_ECODE_FPD 0x0F
#define KI_LA_ECODE_FPE 0x12
#define KI_LA_BREAK_DEBUG_SERVICE 0x002A0001UL
#define KI_LA_BREAK_FASTFAIL 0x002A0003UL

#define KD_BREAKPOINT_TYPE ULONG
#define KD_BREAKPOINT_SIZE sizeof(ULONG)
#define KD_BREAKPOINT_VALUE 0x002A0000
#define KD_ASSERT_BREAKPOINT_SIZE KD_BREAKPOINT_SIZE
#define KI_BREAKPOINT_PC_ADJUST 0

#define KeGetContextSwitches(Prcb) ((Prcb)->KeContextSwitches)
#define KiQueryEffectiveProcessorMhz(Number) (KiProcessorBlock[(Number)]->MHz)
#define Ki386PerfEnd()

#define KiPrcbDpcTimeCount(Prcb) ((Prcb)->DpcTimeCount)
#define KiPrcbDpcTimeLimit(Prcb) ((Prcb)->DpcTimeLimitTicks)
#define KiPrcbDpcWatchdogCount(Prcb) ((Prcb)->DpcWatchdogCount)
#define KiPrcbDpcWatchdogPeriod(Prcb) ((Prcb)->DpcWatchdogPeriodTicks)
#define KiPrcbContext(Prcb) ((Prcb)->Context)

#define KI_PRCB_CPU_TYPE_OFFSET 0
#define KI_PRCB_VENDOR_STRING_OFFSET 0
#define KI_PRCB_CONTEXT_OFFSET FIELD_OFFSET(KPRCB, Context)

#define KiClockTickSuspended(Prcb) ((VOID)(Prcb), FALSE)
#define KiClockTimerInserted(DueTime) ((VOID)(DueTime))
#define KiQueryClockTickBaseline(Counter, Remainder, Stopped) KiQueryClockCatchUpBaseline(Counter, Remainder, Stopped)
#define KiQueryClockStoppedTicks() (KdTimerDifference.QuadPart)

#define KiIsUserModeTrap(TrapFrame) (((TrapFrame)->Prmd & KI_LA_PRMD_PPLV) != 0)
#define KiGetContextPreviousMode(Context) \
    (((LONG64)(Context)->Pc < 0) ? KernelMode : UserMode)

#ifdef __cplusplus
extern "C" {
#endif
PKTRAP_FRAME NTAPI KeGetTrapFrame(_In_ PKTHREAD Thread);
PKEXCEPTION_FRAME NTAPI KeGetExceptionFrame(_In_ PKTHREAD Thread);
ULONG_PTR NTAPI KeGetTrapFramePc(_In_ PKTRAP_FRAME TrapFrame);
BOOLEAN NTAPI KeGetTrapFrameInterruptState(_In_ PKTRAP_FRAME TrapFrame);
VOID NTAPI KeSweepICache(_In_opt_ PVOID BaseAddress, _In_ SIZE_T FlushSize);
DECLSPEC_NORETURN VOID KiExceptionExit(_In_ PKTRAP_FRAME TrapFrame, _In_opt_ PKEXCEPTION_FRAME ExceptionFrame);
NTHALAPI NTSTATUS NTAPI HalAllocateAdapterChannel(_In_ PADAPTER_OBJECT AdapterObject,
                                                  _In_ PWAIT_CONTEXT_BLOCK Wcb,
                                                  _In_ ULONG NumberOfMapRegisters,
                                                  _In_ PDRIVER_CONTROL ExecutionRoutine);
ULONG64 NTAPI KiQueryProcessorCycles(VOID);
VOID NTAPI KiRefreshProcessorRunTime(_In_ PKPRCB Prcb);
BOOLEAN NTAPI KiUserTrap(_In_ PKTRAP_FRAME TrapFrame);
typedef struct _KI_LA_LARGE_STACK
{
    PKTRAP_FRAME TrapFrame;
    PVOID OldStack;
} KI_LA_LARGE_STACK;

ULONG NTAPI KiLaTrapDispatch(_Inout_ PKTRAP_FRAME TrapFrame);
VOID NTAPI KiLaInterruptDispatch(_Inout_ PKTRAP_FRAME TrapFrame);
BOOLEAN NTAPI KiLaSystemService(_Inout_ PKTRAP_FRAME TrapFrame);
KI_LA_LARGE_STACK NTAPI KiLaMoveToLargeStack(_In_ PKTRAP_FRAME TrapFrame);
ULONG NTAPI KiLaConvertToGuiThread(_In_opt_ PVOID OldStack, _Inout_ PKTRAP_FRAME TrapFrame);
VOID NTAPI KiLaSynchronizeInterruptMask(VOID);
VOID NTAPI KiLaSetInterruptEnabled(_In_ ULONG Mask, _In_ BOOLEAN Enable);
VOID NTAPI KiLaRequestSoftwareInterrupt(_In_ KIRQL Irql);
VOID NTAPI KiLaClearSoftwareInterrupt(_In_ KIRQL Irql);
VOID NTAPI KiLaInitializeTrapVector(VOID);
VOID NTAPI KiLaDeliverUserApc(_Inout_ PKTRAP_FRAME TrapFrame);
DECLSPEC_NORETURN VOID NTAPI KiLaUnimplemented(_In_ const CHAR *Routine);
NTSTATUS NTAPI KiLaCopyToUser(_Out_ PVOID Destination, _In_ const VOID *Source, _In_ SIZE_T Length);
NTSTATUS NTAPI KiLaCopyFromUser(_Out_ PVOID Destination, _In_ const VOID *Source, _In_ SIZE_T Length);
ULONG_PTR KiLaCallService(_In_ PVOID Routine, _In_ const ULONG_PTR *Arguments, _In_ ULONG StackArguments);
VOID KiLaTrapEntry(VOID);
DECLSPEC_NORETURN VOID KiLaExitToTrapFrame(_In_ PKTRAP_FRAME TrapFrame);
VOID KiThreadStartup(VOID);
VOID NTAPI KiRetireDpcListInDpcStack(_In_ PKPRCB Prcb, _In_ PVOID DpcStack);
BOOLEAN NTAPI KiSwapContextResume(_In_ BOOLEAN ApcBypass, _In_ PKTHREAD OldThread, _In_ PKTHREAD NewThread);
VOID NTAPI HalpLaClockInterrupt(_In_ PKTRAP_FRAME TrapFrame);
VOID NTAPI KiLaInitializePcr(_Out_ PKPCR Pcr, _In_ PKTHREAD Thread, _In_ ULONG Number, _In_ PVOID DpcStack);
BOOLEAN NTAPI KiLaAllocateInterruptTable(_In_ ULONG Number);
BOOLEAN NTAPI KiIpiServiceRoutine(_In_opt_ PKTRAP_FRAME TrapFrame, _In_opt_ PKEXCEPTION_FRAME ExceptionFrame);
VOID NTAPI KiIpiSendTbFlush(_In_ KAFFINITY Targets, _In_opt_ PVOID Address, _In_ ULONG Pages);
ULONG HalpLaAcknowledgeIpi(VOID);
#ifdef __cplusplus
}
#endif

FORCEINLINE
PKTHREAD
_KeGetCurrentThread(VOID)
{
    PKTHREAD Thread;

    __asm__ __volatile__("ld.d %0, $r21, %1"
                         : "=r"(Thread)
                         : "i"(FIELD_OFFSET(KPCR, Prcb.CurrentThread))
                         : "memory");
    return Thread;
}

FORCEINLINE
PULONG_PTR
KiGetUserModeStackAddress(VOID)
{
    return (PULONG_PTR)&_KeGetCurrentThread()->TrapFrame->Sp;
}

FORCEINLINE
BOOLEAN
KeDisableInterrupts(VOID)
{
    ULONG_PTR Previous = 0;

    __asm__ __volatile__("csrxchg %0, %1, 0x0"
                         : "+r"(Previous)
                         : "r"(KI_LA_CRMD_IE)
                         : "memory");
    return (Previous & KI_LA_CRMD_IE) != 0;
}

FORCEINLINE
VOID
KeRestoreInterrupts(BOOLEAN WereEnabled)
{
    ULONG_PTR Value = WereEnabled ? KI_LA_CRMD_IE : 0;

    __asm__ __volatile__("csrxchg %0, %1, 0x0"
                         : "+r"(Value)
                         : "r"(KI_LA_CRMD_IE)
                         : "memory");
}

FORCEINLINE
VOID
KeInvalidateTlbEntry(_In_ PVOID Address)
{
    ULONG_PTR Asid;

    __asm__ __volatile__("csrrd %0, 0x18" : "=r"(Asid));
    Asid &= KI_LA_ASID_MASK;
    __asm__ __volatile__("dbar 0\n\tinvtlb 6, %0, %1"
                         :
                         : "r"(Asid), "r"(Address)
                         : "memory");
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

FORCEINLINE
ULONG_PTR
KeGetContextFrameRegister(_In_ PCONTEXT Context)
{
    return Context->Fp;
}

FORCEINLINE
VOID
KeSetContextFrameRegister(_Inout_ PCONTEXT Context, _In_ ULONG_PTR Frame)
{
    Context->Fp = Frame;
}

FORCEINLINE
ULONG_PTR
KeGetTrapFrameStackRegister(_In_ PKTRAP_FRAME TrapFrame)
{
    return TrapFrame->Sp;
}

FORCEINLINE
ULONG_PTR
KeGetTrapFrameFrameRegister(_In_ PKTRAP_FRAME TrapFrame)
{
    return TrapFrame->Fp;
}

FORCEINLINE
PKTRAP_FRAME
KiGetLinkedTrapFrame(_In_ PKTRAP_FRAME TrapFrame)
{
    return TrapFrame->TrapFrame;
}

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
    UNREFERENCED_PARAMETER(Thread);
    UNREFERENCED_PARAMETER(TrapFrame);
    UNREFERENCED_PARAMETER(Context);
    UNREFERENCED_PARAMETER(PreviousMode);
    State->Reserved = 0;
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
    _In_ PKTRAP_FRAME TrapFrame)
{
    Thread->TrapFrame = KiGetLinkedTrapFrame(TrapFrame);
}

FORCEINLINE
BOOLEAN
_KeIsExecutingDpc(VOID)
{
    BOOLEAN Enabled = KeDisableInterrupts();
    BOOLEAN Active = KeGetCurrentPrcb()->DpcRoutineActive;

    KeRestoreInterrupts(Enabled);
    return Active;
}
