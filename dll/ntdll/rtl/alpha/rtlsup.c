#include <ntdll.h>

SIZE_T
NTAPI
RtlCompareMemory(
    _In_ const VOID *Source1,
    _In_ const VOID *Source2,
    _In_ SIZE_T Length)
{
    const UCHAR *A = (const UCHAR *)Source1;
    const UCHAR *B = (const UCHAR *)Source2;
    SIZE_T i;
    for (i = 0; i < Length; ++i)
    {
        if (A[i] != B[i]) break;
    }
    return i;
}

SIZE_T
NTAPI
RtlCompareMemoryUlong(
    _In_ PVOID Source,
    _In_ SIZE_T Length,
    _In_ ULONG Pattern)
{
    const ULONG *P = (const ULONG *)Source;
    SIZE_T Count = Length / sizeof(ULONG), i;
    for (i = 0; i < Count; ++i)
    {
        if (P[i] != Pattern) break;
    }
    return i * sizeof(ULONG);
}

VOID
NTAPI
RtlFillMemoryUlong(
    _Out_ PVOID Destination,
    _In_ SIZE_T Length,
    _In_ ULONG Pattern)
{
    ULONG *P = (ULONG *)Destination;
    SIZE_T Count = Length / sizeof(ULONG), i;
    for (i = 0; i < Count; ++i) P[i] = Pattern;
}

VOID
NTAPI
DbgBreakPoint(VOID)
{
    __asm__ __volatile__("call_pal 0x80" ::: "memory");
}

VOID
NTAPI
DbgBreakPointWithStatus(
    _In_ ULONG Status)
{
    register ULONG64 Code __asm__("$16") = Status;
    __asm__ __volatile__("call_pal 0x80" : : "r"(Code) : "memory");
}

ULONG
NTAPI
DebugService(
    _In_ ULONG Service,
    _In_ PVOID Argument1,
    _In_ PVOID Argument2,
    _In_ PVOID Argument3,
    _In_ PVOID Argument4)
{
    UNREFERENCED_PARAMETER(Argument3);
    UNREFERENCED_PARAMETER(Argument4);
    if (Service == 1 && Argument1 != NULL)
    {
        const UCHAR *Src = (const UCHAR *)Argument1;
        ULONG Len = (ULONG)(ULONG_PTR)Argument2;
        WCHAR Buf[256];
        UNICODE_STRING Us;
        ULONG i;
        if (Len > 255)
            Len = 255;
        for (i = 0; i < Len && Src[i]; ++i)
            Buf[i] = (WCHAR)Src[i];
        Buf[i] = 0;
        Us.Buffer = Buf;
        Us.Length = (USHORT)(i * sizeof(WCHAR));
        Us.MaximumLength = sizeof(Buf);
        NtDisplayString(&Us);
        return (ULONG)STATUS_SUCCESS;
    }
    if (Service == 2 && Argument3 != NULL && (ULONG)(ULONG_PTR)Argument4 >= 1)
    {
        ((PCHAR)Argument3)[0] = 'i';
        return 1;
    }
    return (ULONG)STATUS_NOT_IMPLEMENTED;
}

VOID
NTAPI
DebugService2(
    _In_ PVOID Argument1,
    _In_ PVOID Argument2,
    _In_ ULONG Service)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    UNREFERENCED_PARAMETER(Service);
}

VOID
NTAPI
RtlCaptureContext(
    _Out_ PCONTEXT ContextRecord)
{
    ULONG64 Gp, Sp, Fp, Ra, S0, S1, S2, S3, S4, S5;
    __asm__ __volatile__(
        "mov $29, %0\n\t"
        "mov $30, %1\n\t"
        "mov $15, %2\n\t"
        "mov $26, %3\n\t"
        "mov $9, %4\n\t"
        "mov $10, %5\n\t"
        "mov $11, %6\n\t"
        "mov $12, %7\n\t"
        "mov $13, %8\n\t"
        "mov $14, %9\n\t"
        : "=r"(Gp), "=r"(Sp), "=r"(Fp), "=r"(Ra),
          "=r"(S0), "=r"(S1), "=r"(S2), "=r"(S3), "=r"(S4), "=r"(S5));
    RtlZeroMemory(ContextRecord, sizeof(*ContextRecord));
    ContextRecord->ContextFlags = CONTEXT_FULL;
    ContextRecord->IntGp = Gp;
    ContextRecord->IntSp = Sp;
    ContextRecord->IntFp = Fp;
    ContextRecord->IntRa = Ra;
    ContextRecord->Fir = Ra;
    ContextRecord->IntS0 = S0;
    ContextRecord->IntS1 = S1;
    ContextRecord->IntS2 = S2;
    ContextRecord->IntS3 = S3;
    ContextRecord->IntS4 = S4;
    ContextRecord->IntS5 = S5;
    ContextRecord->Psr = 8;
}

ULONG
NTAPI
RtlWalkFrameChain(
    _Out_ PVOID *Callers,
    _In_ ULONG Count,
    _In_ ULONG Flags)
{
    UNREFERENCED_PARAMETER(Callers);
    UNREFERENCED_PARAMETER(Count);
    UNREFERENCED_PARAMETER(Flags);
    return 0;
}

#include <reactos/alpha/pseh.h>

extern BOOLEAN NTAPI
RtlCallVectoredExceptionHandlers(
    _In_ PEXCEPTION_RECORD ExceptionRecord,
    _In_ PCONTEXT ContextRecord);

BOOLEAN
NTAPI
RtlDispatchException(
    _In_ PEXCEPTION_RECORD ExceptionRecord,
    _In_ PCONTEXT ContextRecord)
{
    PTEB Teb = NtCurrentTeb();
    AlphaPsehRegistration *Reg;
    if (!Teb || !ExceptionRecord || !ContextRecord)
        return FALSE;
    if (RtlCallVectoredExceptionHandlers(ExceptionRecord, ContextRecord))
        return TRUE;
    Reg = (AlphaPsehRegistration *)Teb->NtTib.ExceptionList;
    while (Reg && Reg != (AlphaPsehRegistration *)(ULONG_PTR)-1)
    {
        if (Reg->Active && Reg->Target && Reg->Callback)
        {
            EXCEPTION_POINTERS Ptrs;
            LONG Disposition;
            Ptrs.ExceptionRecord = ExceptionRecord;
            Ptrs.ContextRecord = ContextRecord;
            Disposition = ((AlphaPsehFilter)Reg->Callback)(&Ptrs, 0);
            if (Disposition > 0)
            {
                AlphaPsehRegistration *Cur = (AlphaPsehRegistration *)Teb->NtTib.ExceptionList;
                while (Cur && Cur != (AlphaPsehRegistration *)(ULONG_PTR)-1 && Cur != Reg)
                {
                    AlphaPsehRegistration *Next = Cur->Previous;
                    AlphaPsehFinish(Cur, 1);
                    Cur = Next;
                }
                Teb->NtTib.ExceptionList = (PVOID)Reg->Previous;
                Reg->Active = 0;
                Reg->Code = ExceptionRecord->ExceptionCode;
                {
                    PVOID ModBase = NULL;
                    ULONG64 TargetGp = 0;
                    if (RtlPcToFileHeader((PVOID)Reg->Target, &ModBase) && ModBase)
                    {
                        PIMAGE_NT_HEADERS NtHdr = RtlImageNtHeader(ModBase);
                        if (NtHdr && NtHdr->OptionalHeader.AddressOfEntryPoint)
                        {
                            ULONG64 Entry = (ULONG64)ModBase + NtHdr->OptionalHeader.AddressOfEntryPoint;
                            const ULONG *Code = (const ULONG *)(ULONG_PTR)Entry;
                            ULONG Idx = 0;
                            ULONG64 Base = Entry;
                            if (Code[0] == 0xc3a00000U)
                            {
                                Base += 4;
                                Idx = 1;
                            }
                            if ((Code[Idx] >> 26) == 0x09U && ((Code[Idx] >> 21) & 31U) == 29U &&
                                (Code[Idx + 1] >> 26) == 0x08U && ((Code[Idx + 1] >> 21) & 31U) == 29U &&
                                ((Code[Idx + 1] >> 16) & 31U) == 29U)
                            {
                                LONG64 Hi = (SHORT)(Code[Idx] & 0xFFFFU);
                                LONG64 Lo = (SHORT)(Code[Idx + 1] & 0xFFFFU);
                                TargetGp = Base + (Hi << 16) + Lo;
                            }
                        }
                    }
                    if (!TargetGp && Reg->Target)
                    {
                        const ULONG *Scan = (const ULONG *)(ULONG_PTR)Reg->Target;
                        LONG k;
                        for (k = -1; k >= -128; --k)
                        {
                            if ((Scan[k] >> 26) == 0x09U && ((Scan[k] >> 21) & 31U) == 29U &&
                                ((Scan[k] >> 16) & 31U) == 26U &&
                                (Scan[k + 1] >> 26) == 0x08U && ((Scan[k + 1] >> 21) & 31U) == 29U &&
                                ((Scan[k + 1] >> 16) & 31U) == 29U)
                            {
                                ULONG64 Ref = (ULONG64)(ULONG_PTR)&Scan[k];
                                LONG64 Hi = (SHORT)(Scan[k] & 0xFFFFU);
                                LONG64 Lo = (SHORT)(Scan[k + 1] & 0xFFFFU);
                                TargetGp = Ref + (Hi << 16) + Lo;
                                break;
                            }
                        }
                    }
                    if (TargetGp)
                        ContextRecord->IntGp = TargetGp;
                }
                ContextRecord->IntFp = Reg->Frame;
                ContextRecord->IntSp = Reg->Frame;
                ContextRecord->Fir = Reg->Target;
                ContextRecord->Psr = 8;
                return TRUE;
            }
            if (Disposition < 0)
                return TRUE;
        }
        Reg = Reg->Previous;
    }
    return FALSE;
}

/* LdrpWow64PrepareForException is a PVOID pointer defined in dispatch/dispatch.c */

NTSTATUS
NTAPI
RtlGetNativeSystemInformation(
    _In_ SYSTEM_INFORMATION_CLASS SystemInformationClass,
    _Out_ PVOID SystemInformation,
    _In_ ULONG SystemInformationLength,
    _Out_opt_ PULONG ReturnLength)
{
    return NtQuerySystemInformation(SystemInformationClass, SystemInformation, SystemInformationLength, ReturnLength);
}

#ifndef WOW64_SUPPORTED
NTSTATUS
NTAPI
RtlWow64GetThreadContext(
    _In_ HANDLE ThreadHandle,
    _Inout_ PVOID ThreadContext)
{
    return NtQueryInformationThread(ThreadHandle, ThreadWow64Context, ThreadContext, sizeof(WOW64_CONTEXT), NULL);
}

NTSTATUS
NTAPI
RtlWow64SetThreadContext(
    _In_ HANDLE ThreadHandle,
    _In_ const VOID *ThreadContext)
{
    return NtSetInformationThread(ThreadHandle, ThreadWow64Context, (PVOID)ThreadContext, sizeof(WOW64_CONTEXT));
}
#endif

VOID
NTAPI
DbgUserBreakPoint(VOID)
{
    __asm__ __volatile__("call_pal 0x80" ::: "memory");
}

extern VOID NTAPI LdrpInit(PCONTEXT Context, PVOID SystemArgument1, PVOID SystemArgument2);
extern BOOLEAN NTAPI RtlDispatchException(PEXCEPTION_RECORD ExceptionRecord, PCONTEXT Context);

VOID
NTAPI
LdrInitializeThunk(
    _In_ ULONG NormalContext,
    _In_ ULONG SystemArgument1,
    _In_ ULONG SystemArgument2,
    _In_ ULONG SystemArgument3)
{
    UNREFERENCED_PARAMETER(SystemArgument3);
    LdrpInit((PCONTEXT)(ULONG_PTR)NormalContext,
             (PVOID)(ULONG_PTR)SystemArgument1,
             (PVOID)(ULONG_PTR)SystemArgument2);
    if (NormalContext)
    {
        NtContinue((PCONTEXT)(ULONG_PTR)NormalContext, FALSE);
    }
}

VOID
NTAPI
KiUserApcDispatcherC(
    _In_ PVOID NormalContext,
    _In_ PVOID SystemArgument1,
    _In_ PVOID SystemArgument2,
    _In_ PKNORMAL_ROUTINE NormalRoutine,
    _In_ PCONTEXT Context)
{
    NTSTATUS Status;
    if (NormalRoutine)
    {
        if ((PVOID)NormalRoutine == (PVOID)LdrInitializeThunk)
        {
            if (NtCurrentPeb() && (NtCurrentPeb()->Ldr || !NtCurrentPeb()->ProcessHeap))
            {
                LdrpInit(Context, SystemArgument1, SystemArgument2);
            }
            Status = NtContinue(Context, FALSE);
            RtlRaiseStatus(Status);
        }
        NormalRoutine(NormalContext, SystemArgument1, SystemArgument2);
    }
    Status = NtContinue(Context, TRUE);
    RtlRaiseStatus(Status);
}

__asm__(
    ".text\n"
    ".align 4\n"
    ".globl KiUserApcDispatcher\n"
    "KiUserApcDispatcher:\n"
    "  ldgp $29, 0($27)\n"
    "  mov $30, $20\n"
    "  lda $30, -32($30)\n"
    "  jsr $26, KiUserApcDispatcherC\n"
    "  br $31, .\n"
);

VOID
NTAPI
KiUserExceptionDispatcher(
    _In_ PEXCEPTION_RECORD ExceptionRecord,
    _In_ PCONTEXT Context)
{
    NTSTATUS Status;
    if (RtlDispatchException(ExceptionRecord, Context))
    {
        Status = NtContinue(Context, FALSE);
    }
    else
    {
        Status = NtRaiseException(ExceptionRecord, Context, FALSE);
    }
    RtlRaiseStatus(Status);
}

#undef RtlFillMemory
VOID
NTAPI
RtlFillMemory(
    _Out_writes_bytes_all_(Length) PVOID Destination,
    _In_ SIZE_T Length,
    _In_ UCHAR Fill)
{
    memset(Destination, Fill, Length);
}

#undef RtlMoveMemory
VOID
NTAPI
RtlMoveMemory(
    _Out_writes_bytes_all_(Length) PVOID Destination,
    _In_reads_bytes_(Length) const VOID *Source,
    _In_ SIZE_T Length)
{
    memmove(Destination, Source, Length);
}

#undef RtlZeroMemory
VOID
NTAPI
RtlZeroMemory(
    _Out_writes_bytes_all_(Length) PVOID Destination,
    _In_ SIZE_T Length)
{
    memset(Destination, 0, Length);
}

static LIST_ENTRY RtlpAlphaFunctionTableListHead = {
    &RtlpAlphaFunctionTableListHead,
    &RtlpAlphaFunctionTableListHead
};

PLIST_ENTRY
NTAPI
RtlGetFunctionTableListHead(VOID)
{
    return &RtlpAlphaFunctionTableListHead;
}

BOOLEAN
NTAPI
RtlAddFunctionTable(
    _In_ PVOID FunctionTable,
    _In_ ULONG EntryCount,
    _In_ ULONG_PTR BaseAddress)
{
    UNREFERENCED_PARAMETER(FunctionTable);
    UNREFERENCED_PARAMETER(EntryCount);
    UNREFERENCED_PARAMETER(BaseAddress);
    return FALSE;
}

NTSTATUS
NTAPI
RtlAddGrowableFunctionTable(
    _Out_ PVOID *DynamicTable,
    _In_ PVOID FunctionTable,
    _In_ ULONG EntryCount,
    _In_ ULONG MaximumEntryCount,
    _In_ ULONG_PTR RangeBase,
    _In_ ULONG_PTR RangeEnd)
{
    if (DynamicTable) *DynamicTable = NULL;
    UNREFERENCED_PARAMETER(FunctionTable);
    UNREFERENCED_PARAMETER(EntryCount);
    UNREFERENCED_PARAMETER(MaximumEntryCount);
    UNREFERENCED_PARAMETER(RangeBase);
    UNREFERENCED_PARAMETER(RangeEnd);
    return STATUS_NOT_IMPLEMENTED;
}

BOOLEAN
NTAPI
RtlDeleteFunctionTable(
    _In_ PVOID FunctionTable)
{
    UNREFERENCED_PARAMETER(FunctionTable);
    return FALSE;
}

VOID
NTAPI
RtlDeleteGrowableFunctionTable(
    _In_ PVOID DynamicTable)
{
    UNREFERENCED_PARAMETER(DynamicTable);
}

VOID
NTAPI
RtlGrowFunctionTable(
    _Inout_ PVOID DynamicTable,
    _In_ ULONG NewEntryCount)
{
    UNREFERENCED_PARAMETER(DynamicTable);
    UNREFERENCED_PARAMETER(NewEntryCount);
}

BOOLEAN
NTAPI
RtlInstallFunctionTableCallback(
    _In_ ULONG_PTR TableIdentifier,
    _In_ ULONG_PTR BaseAddress,
    _In_ ULONG Length,
    _In_ PVOID Callback,
    _In_opt_ PVOID Context,
    _In_opt_ PCWSTR OutOfProcessCallbackDll)
{
    UNREFERENCED_PARAMETER(TableIdentifier);
    UNREFERENCED_PARAMETER(BaseAddress);
    UNREFERENCED_PARAMETER(Length);
    UNREFERENCED_PARAMETER(Callback);
    UNREFERENCED_PARAMETER(Context);
    UNREFERENCED_PARAMETER(OutOfProcessCallbackDll);
    return FALSE;
}

PRUNTIME_FUNCTION
NTAPI
RtlLookupFunctionEntry(
    _In_ DWORD64 ControlPc,
    _Out_ PDWORD64 ImageBase,
    _Inout_opt_ PUNWIND_HISTORY_TABLE HistoryTable)
{
    if (ImageBase) *ImageBase = 0;
    UNREFERENCED_PARAMETER(ControlPc);
    UNREFERENCED_PARAMETER(HistoryTable);
    return NULL;
}

PVOID
NTAPI
RtlLookupFunctionTable(
    _In_ ULONG_PTR ControlPc,
    _Out_ PVOID *ImageBase,
    _Out_ PULONG SizeOfTable)
{
    if (ImageBase) *ImageBase = NULL;
    if (SizeOfTable) *SizeOfTable = 0;
    UNREFERENCED_PARAMETER(ControlPc);
    return NULL;
}

VOID
NTAPI
RtlGetCallersAddress(
    _Out_ PVOID *CallersAddress,
    _Out_ PVOID *CallersCaller)
{
    if (CallersAddress) *CallersAddress = NULL;
    if (CallersCaller) *CallersCaller = NULL;
}

VOID
NTAPI
RtlInitializeContext(
    _In_ HANDLE ProcessHandle,
    _Out_ PCONTEXT ThreadContext,
    _In_opt_ PVOID ThreadStartParam,
    _In_ PTHREAD_START_ROUTINE ThreadStartAddress,
    _In_ PINITIAL_TEB InitialTeb)
{
    UNREFERENCED_PARAMETER(ProcessHandle);
    memset(ThreadContext, 0, sizeof(*ThreadContext));
    ThreadContext->ContextFlags = CONTEXT_FULL;
    ThreadContext->Fir = (ULONG64)(ULONG_PTR)ThreadStartAddress;
    ThreadContext->IntT12 = (ULONG64)(ULONG_PTR)ThreadStartAddress;
    ThreadContext->IntRa = (ULONG64)(ULONG_PTR)RtlExitUserThread;
    ThreadContext->IntA0 = (ULONG64)(ULONG_PTR)ThreadStartParam;
    ThreadContext->Psr = 8;
    if (InitialTeb)
    {
        ThreadContext->IntSp = ((ULONG64)(ULONG_PTR)InitialTeb) & ~15ULL;
    }
}

VOID
NTAPI
RtlRestoreContext(
    _In_ PCONTEXT ContextRecord,
    _In_opt_ PEXCEPTION_RECORD ExceptionRecord)
{
    UNREFERENCED_PARAMETER(ContextRecord);
    UNREFERENCED_PARAMETER(ExceptionRecord);
    for (;;)
    {
        __asm__ __volatile__("call_pal 0x80" ::: "memory");
    }
}

VOID
NTAPI
RtlUnwind(
    _In_opt_ PVOID TargetFrame,
    _In_opt_ PVOID TargetIp,
    _In_opt_ PEXCEPTION_RECORD ExceptionRecord,
    _In_ PVOID ReturnValue)
{
    UNREFERENCED_PARAMETER(TargetFrame);
    UNREFERENCED_PARAMETER(TargetIp);
    UNREFERENCED_PARAMETER(ExceptionRecord);
    UNREFERENCED_PARAMETER(ReturnValue);
}

VOID
NTAPI
RtlUnwindEx(
    _In_opt_ PVOID TargetFrame,
    _In_opt_ PVOID TargetIp,
    _In_opt_ PEXCEPTION_RECORD ExceptionRecord,
    _In_ PVOID ReturnValue,
    _In_ PCONTEXT ContextRecord,
    _In_opt_ PVOID HistoryTable)
{
    UNREFERENCED_PARAMETER(TargetFrame);
    UNREFERENCED_PARAMETER(TargetIp);
    UNREFERENCED_PARAMETER(ExceptionRecord);
    UNREFERENCED_PARAMETER(ReturnValue);
    UNREFERENCED_PARAMETER(ContextRecord);
    UNREFERENCED_PARAMETER(HistoryTable);
}

PEXCEPTION_ROUTINE
NTAPI
RtlVirtualUnwind(
    _In_ ULONG HandlerType,
    _In_ ULONG64 ImageBase,
    _In_ ULONG64 ControlPc,
    _In_ PRUNTIME_FUNCTION FunctionEntry,
    _Inout_ PCONTEXT ContextRecord,
    _Out_ PVOID *HandlerData,
    _Out_ PULONG64 EstablisherFrame,
    _Inout_opt_ PKNONVOLATILE_CONTEXT_POINTERS ContextPointers)
{
    if (HandlerData) *HandlerData = NULL;
    if (EstablisherFrame) *EstablisherFrame = 0;
    UNREFERENCED_PARAMETER(HandlerType);
    UNREFERENCED_PARAMETER(ImageBase);
    UNREFERENCED_PARAMETER(ControlPc);
    UNREFERENCED_PARAMETER(FunctionEntry);
    UNREFERENCED_PARAMETER(ContextRecord);
    UNREFERENCED_PARAMETER(ContextPointers);
    return NULL;
}

NTSTATUS
NTAPI
RtlVirtualUnwind2(
    _In_ ULONG HandlerType,
    _In_ ULONG_PTR ImageBase,
    _In_ ULONG_PTR ControlPc,
    _In_ PRUNTIME_FUNCTION FunctionEntry,
    _Inout_ PCONTEXT ContextRecord,
    _In_opt_ PBOOLEAN MachineFrameUnwound,
    _Out_ PVOID *HandlerData,
    _Out_ PULONG_PTR EstablisherFrame,
    _Inout_opt_ PKNONVOLATILE_CONTEXT_POINTERS ContextPointers,
    _In_opt_ PULONG_PTR LowLimit,
    _In_opt_ PULONG_PTR HighLimit,
    _Out_ PEXCEPTION_ROUTINE *HandlerRoutine,
    _In_ ULONG UnwindFlags)
{
    if (MachineFrameUnwound) *MachineFrameUnwound = FALSE;
    if (HandlerData) *HandlerData = NULL;
    if (EstablisherFrame) *EstablisherFrame = 0;
    if (HandlerRoutine) *HandlerRoutine = NULL;
    UNREFERENCED_PARAMETER(HandlerType);
    UNREFERENCED_PARAMETER(ImageBase);
    UNREFERENCED_PARAMETER(ControlPc);
    UNREFERENCED_PARAMETER(FunctionEntry);
    UNREFERENCED_PARAMETER(ContextRecord);
    UNREFERENCED_PARAMETER(ContextPointers);
    UNREFERENCED_PARAMETER(LowLimit);
    UNREFERENCED_PARAMETER(HighLimit);
    UNREFERENCED_PARAMETER(UnwindFlags);
    return STATUS_SUCCESS;
}

EXCEPTION_DISPOSITION
NTAPI
__C_specific_handler(
    _In_ PEXCEPTION_RECORD ExceptionRecord,
    _In_ PVOID EstablisherFrame,
    _Inout_ PCONTEXT ContextRecord,
    _Inout_ PDISPATCHER_CONTEXT DispatcherContext)
{
    UNREFERENCED_PARAMETER(ExceptionRecord);
    UNREFERENCED_PARAMETER(EstablisherFrame);
    UNREFERENCED_PARAMETER(ContextRecord);
    UNREFERENCED_PARAMETER(DispatcherContext);
    return ExceptionContinueSearch;
}

VOID
NTAPI
_local_unwind(
    _In_ PVOID TargetFrame,
    _In_ PVOID TargetIp)
{
    UNREFERENCED_PARAMETER(TargetFrame);
    UNREFERENCED_PARAMETER(TargetIp);
}

int
__cdecl
_setjmpex(
    _Out_ PVOID Buffer,
    _In_opt_ PVOID Frame)
{
    UNREFERENCED_PARAMETER(Buffer);
    UNREFERENCED_PARAMETER(Frame);
    return 0;
}

VOID
NTAPI
RtlRaiseException(
    _In_ PEXCEPTION_RECORD ExceptionRecord)
{
    CONTEXT Context;

    RtlZeroMemory(&Context, sizeof(Context));
    Context.ContextFlags = CONTEXT_FULL;
    RtlCaptureContext(&Context);
    ExceptionRecord->ExceptionAddress = _ReturnAddress();
    ExceptionRecord->ExceptionFlags |= EXCEPTION_SOFTWARE_ORIGINATE;

    if (!RtlDispatchException(ExceptionRecord, &Context))
    {
        ZwRaiseException(ExceptionRecord, &Context, FALSE);
    }
    RtlRestoreContext(&Context, NULL);
}

void
__cdecl
longjmp(
    jmp_buf Buffer,
    int Value)
{
    UNREFERENCED_PARAMETER(Buffer);
    UNREFERENCED_PARAMETER(Value);
    for (;;)
    {
        __asm__ __volatile__("call_pal 0x80" ::: "memory");
    }
}
