/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0 (https://spdx.org/licenses/GPL-3.0)
 * PURPOSE:     LoongArch64 processor state, cache maintenance and diagnostics
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntoskrnl.h>

#define KI_LA_CSR_READ(Csr, Value) __asm__ __volatile__("csrrd %0, %1" : "=r"(Value) : "i"(Csr) : "memory")
#define KI_LA_CSR_WRITE(Csr, Value) \
    do { ULONG_PTR KiValue = (Value); __asm__ __volatile__("csrwr %0, %1" : "+r"(KiValue) : "i"(Csr) : "memory"); } while (0)

const CHAR * volatile KiLaUnimplementedRoutine;

FORCEINLINE
ULONG
KiLaReadCpucfg(_In_ ULONG Word)
{
    ULONG_PTR Value;

    __asm__ __volatile__("cpucfg %0, %1" : "=r"(Value) : "r"((ULONG_PTR)Word));
    return (ULONG)Value;
}

static
ULONG
KiLaCacheLine(_In_ ULONG Word)
{
    ULONG Value = KiLaReadCpucfg(Word);

    return Value ? (1UL << ((Value >> 24) & 0x7F)) : 0;
}

DECLSPEC_NORETURN
VOID
NTAPI
KiLaUnimplemented(_In_ const CHAR *Routine)
{
    _disable();
    if (KiLaUnimplementedRoutine == NULL)
    {
        KiLaUnimplementedRoutine = Routine;
        DbgPrint("LA64: unimplemented %s\n", Routine);
        KeBugCheckEx(KMODE_EXCEPTION_NOT_HANDLED, STATUS_NOT_IMPLEMENTED, (ULONG_PTR)Routine, 0, 0);
    }

    for (;;)
        __asm__ __volatile__("idle 0" ::: "memory");
}

#undef _disable
#undef _enable
void
__cdecl
_disable(void)
{
    ULONG_PTR Value = 0;

    __asm__ __volatile__("csrxchg %0, %1, 0x0" : "+r"(Value) : "r"(KI_LA_CRMD_IE) : "memory");
}

void
__cdecl
_enable(void)
{
    ULONG_PTR Value = KI_LA_CRMD_IE;

    __asm__ __volatile__("csrxchg %0, %0, 0x0" : "+r"(Value) :: "memory");
}

ULONG KiDmaIoCoherency;

VOID
NTAPI
KeSetDmaIoCoherency(_In_ ULONG Coherency)
{
    KiDmaIoCoherency = Coherency;
}

ULONG
NTAPI
KeGetCurrentProcessorNumber(VOID)
{
    return KeGetCurrentPrcb()->Number;
}

PTEB NTAPI KiLaCurrentTeb(VOID) __asm__("NtCurrentTeb");

PTEB
NTAPI
KiLaCurrentTeb(VOID)
{
    return (PTEB)KeGetCurrentThread()->Teb;
}

ULONG
NTAPI
KeGetRecommendedSharedDataAlignment(VOID)
{
    ULONG Line = 0;
    ULONG Word;

    for (Word = 0x11; Word <= 0x14; ++Word)
        Line = max(Line, KiLaCacheLine(Word));

    return Line ? Line : PAGE_SIZE;
}

VOID
FASTCALL
KeZeroPages(_Out_writes_bytes_(Size) PVOID Address, _In_ ULONG Size)
{
    ASSERT(((ULONG_PTR)Address & (PAGE_SIZE - 1)) == 0);
    ASSERT((Size & (PAGE_SIZE - 1)) == 0);
    RtlZeroMemory(Address, Size);
}

VOID
NTAPI
KeSweepICache(_In_opt_ PVOID BaseAddress, _In_ SIZE_T FlushSize)
{
    UNREFERENCED_PARAMETER(BaseAddress);
    UNREFERENCED_PARAMETER(FlushSize);
    /* TODO: other processors need an IPI that executes IBAR before SMP starts */
    __asm__ __volatile__("dbar 0\n\tibar 0" ::: "memory");
}

VOID
FASTCALL
KeInvalidateRangeAllCaches(_In_ PVOID BaseAddress, _In_ ULONG Length)
{
    UNREFERENCED_PARAMETER(BaseAddress);
    UNREFERENCED_PARAMETER(Length);
    __asm__ __volatile__("dbar 0" ::: "memory");
}

ULONG64
NTAPI
KiQueryProcessorCycles(VOID)
{
    ULONG64 Counter;

    __asm__ __volatile__("rdtime.d %0, $zero" : "=r"(Counter));
    return Counter;
}

VOID
NTAPI
KiRefreshProcessorRunTime(_In_ PKPRCB Prcb)
{
    UNREFERENCED_PARAMETER(Prcb);
}

VOID
NTAPI
KiSaveProcessorControlState(_Out_ PKPROCESSOR_STATE ProcessorState)
{
    PKSPECIAL_REGISTERS Registers = &ProcessorState->SpecialRegisters;

    KI_LA_CSR_READ(0x0, Registers->Crmd);
    KI_LA_CSR_READ(0x1, Registers->Prmd);
    KI_LA_CSR_READ(0x2, Registers->Euen);
    KI_LA_CSR_READ(0x3, Registers->Misc);
    KI_LA_CSR_READ(0x4, Registers->Ecfg);
    KI_LA_CSR_READ(0x5, Registers->Estat);
    KI_LA_CSR_READ(0x6, Registers->Era);
    KI_LA_CSR_READ(0x7, Registers->Badv);
    KI_LA_CSR_READ(0x8, Registers->Badi);
    KI_LA_CSR_READ(0xC, Registers->Eentry);
    KI_LA_CSR_READ(0x18, Registers->Asid);
    KI_LA_CSR_READ(0x19, Registers->Pgdl);
    KI_LA_CSR_READ(0x1A, Registers->Pgdh);
    KI_LA_CSR_READ(0x1C, Registers->Pwcl);
    KI_LA_CSR_READ(0x1D, Registers->Pwch);
    KI_LA_CSR_READ(0x1E, Registers->Stlbps);
    KI_LA_CSR_READ(0x88, Registers->Tlbrentry);
    KI_LA_CSR_READ(0x180, Registers->Dmw[0]);
    KI_LA_CSR_READ(0x181, Registers->Dmw[1]);
    KI_LA_CSR_READ(0x182, Registers->Dmw[2]);
    KI_LA_CSR_READ(0x183, Registers->Dmw[3]);
    KI_LA_CSR_READ(0x41, Registers->Tcfg);
    KI_LA_CSR_READ(0x40, Registers->Tid);
    KI_LA_CSR_READ(0x30, Registers->Save[0]);
    KI_LA_CSR_READ(0x31, Registers->Save[1]);
}

VOID
NTAPI
KiRestoreProcessorControlState(_In_ PKPROCESSOR_STATE ProcessorState)
{
    PKSPECIAL_REGISTERS Registers = &ProcessorState->SpecialRegisters;

    _disable();
    KI_LA_CSR_WRITE(0xC, Registers->Eentry);
    KI_LA_CSR_WRITE(0x2, Registers->Euen);
    KI_LA_CSR_WRITE(0x4, Registers->Ecfg);
    KI_LA_CSR_WRITE(0x30, Registers->Save[0]);
}

VOID
NTAPI
KiSaveProcessorState(_In_ PKTRAP_FRAME TrapFrame, _In_ PKEXCEPTION_FRAME ExceptionFrame)
{
    PKPROCESSOR_STATE State = &KeGetCurrentPrcb()->ProcessorState;

    State->ContextFrame.ContextFlags = CONTEXT_FULL;
    KeTrapFrameToContext(TrapFrame, ExceptionFrame, &State->ContextFrame);
    KiSaveProcessorControlState(State);
}

VOID
NTAPI
KiRestoreProcessorState(_In_ PKTRAP_FRAME TrapFrame, _In_ PKEXCEPTION_FRAME ExceptionFrame)
{
    PKPROCESSOR_STATE State = &KeGetCurrentPrcb()->ProcessorState;

    KeContextToTrapFrame(&State->ContextFrame, ExceptionFrame, TrapFrame,
                         State->ContextFrame.ContextFlags, KernelMode);
    KiRestoreProcessorControlState(State);
}

VOID
KiDisplayBugCheckRegisterState(
    _In_opt_ PKTRAP_FRAME TrapFrame,
    _In_ PCONTEXT Context)
{
    static const PCSTR Names[32] =
    {
        "zero", "ra", "tp", "sp", "a0", "a1", "a2", "a3",
        "a4", "a5", "a6", "a7", "t0", "t1", "t2", "t3",
        "t4", "t5", "t6", "t7", "t8", "r21", "fp", "s0",
        "s1", "s2", "s3", "s4", "s5", "s6", "s7", "s8"
    };
    CHAR Line[128];
    CONTEXT Local;
    const ULONG64 *Gpr;
    ULONG Index;

    if (TrapFrame != NULL)
    {
        RtlZeroMemory(&Local, sizeof(Local));
        Local.ContextFlags = CONTEXT_FULL;
        KeTrapFrameToContext(TrapFrame, NULL, &Local);
        Context = &Local;
        RtlStringCbPrintfA(Line, sizeof(Line), "era=%016I64x prmd=%016I64x estat=%016I64x\r\n",
                           TrapFrame->Era, TrapFrame->Prmd, TrapFrame->Estat);
        KiDisplayAndLogBugCheckString(Line);
        RtlStringCbPrintfA(Line, sizeof(Line), "badv=%016I64x badi=%016I64x\r\n",
                           TrapFrame->Badv, TrapFrame->Badi);
    }
    else
    {
        RtlStringCbPrintfA(Line, sizeof(Line), "pc=%016I64x\r\n", Context->Pc);
    }
    KiDisplayAndLogBugCheckString(Line);

    Gpr = &Context->R0;
    for (Index = 1; Index < RTL_NUMBER_OF(Names); Index += 3)
    {
        if (Index + 2 < RTL_NUMBER_OF(Names))
        {
            RtlStringCbPrintfA(Line, sizeof(Line), "%-4s=%016I64x %-4s=%016I64x %-4s=%016I64x\r\n",
                               Names[Index], Gpr[Index], Names[Index + 1], Gpr[Index + 1],
                               Names[Index + 2], Gpr[Index + 2]);
        }
        else
        {
            RtlStringCbPrintfA(Line, sizeof(Line), "%-4s=%016I64x\r\n", Names[Index], Gpr[Index]);
        }
        KiDisplayAndLogBugCheckString(Line);
    }
}

PVOID
NTAPI
KeSwitchKernelStack(_In_ PVOID StackBase, _In_ PVOID StackLimit)
{
    UNREFERENCED_PARAMETER(StackBase);
    UNREFERENCED_PARAMETER(StackLimit);
    /* TODO: relocate the frames and trap frames for large GUI stacks */
    KiLaUnimplemented("KeSwitchKernelStack");
}

NTSTATUS NTAPI NtVdmControl(ULONG ControlCode, PVOID ControlData)
{
    UNREFERENCED_PARAMETER(ControlCode);
    UNREFERENCED_PARAMETER(ControlData);
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
NTAPI
NtSetLdtEntries(
    _In_ ULONG Selector1,
    _In_ LDT_ENTRY LdtEntry1,
    _In_ ULONG Selector2,
    _In_ LDT_ENTRY LdtEntry2)
{
    UNREFERENCED_PARAMETER(Selector1);
    UNREFERENCED_PARAMETER(LdtEntry1);
    UNREFERENCED_PARAMETER(Selector2);
    UNREFERENCED_PARAMETER(LdtEntry2);
    return STATUS_NOT_IMPLEMENTED;
}

VOID
NTAPI
KeFlushEntireTb(_In_ BOOLEAN Invalid, _In_ BOOLEAN AllProcessors)
{
    UNREFERENCED_PARAMETER(Invalid);
    if (AllProcessors && (KeNumberProcessors > 1))
        KiIpiSendTbFlush(KeActiveProcessors.Bitmap[0], NULL, 0);
    else
        KeFlushCurrentTb();
}

VOID
NTAPI
KeFlushIoBuffers(_In_ PMDL Mdl, _In_ BOOLEAN ReadOperation, _In_ BOOLEAN DmaOperation)
{
    UNREFERENCED_PARAMETER(Mdl);
    UNREFERENCED_PARAMETER(ReadOperation);
    if (DmaOperation && !KiDmaIoCoherency)
        KiLaUnimplemented("KeFlushIoBuffers");
    __asm__ __volatile__("dbar 0" ::: "memory");
}

BOOLEAN
NTAPI
KeInvalidateAllCaches(VOID)
{
    return FALSE;
}

NTSTATUS
NTAPI
KxSaveFloatingPointState(_Out_ PKFLOATING_SAVE FloatSave)
{
    ULONG Fcsr;

    __asm__ __volatile__("movfcsr2gr %0, $fcsr0" : "=r"(Fcsr));
    FloatSave->Fcsr = Fcsr;
    FloatSave->Reserved = 0;
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
KxRestoreFloatingPointState(_In_ PKFLOATING_SAVE FloatSave)
{
    __asm__ __volatile__("movgr2fcsr $fcsr0, %0" : : "r"(FloatSave->Fcsr) : "memory");
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
KeSaveExtendedProcessorState(_In_ ULONG64 Mask, _Out_ PXSTATE_SAVE XStateSave)
{
    ULONG64 OptionalMask = Mask & ~XSTATE_MASK_LEGACY;

    UNREFERENCED_PARAMETER(XStateSave);
    if (OptionalMask != 0)
        KeBugCheckEx(INVALID_EXTENDED_PROCESSOR_STATE, 0, 0, (ULONG)OptionalMask, (ULONG)(OptionalMask >> 32));
    return STATUS_SUCCESS;
}

VOID
NTAPI
KeRestoreExtendedProcessorState(_In_ PXSTATE_SAVE XStateSave)
{
    UNREFERENCED_PARAMETER(XStateSave);
}

ULONG64
NTAPI
RtlGetEnabledExtendedFeatures(_In_ ULONG64 FeatureMask)
{
    UNREFERENCED_PARAMETER(FeatureMask);
    return 0;
}
