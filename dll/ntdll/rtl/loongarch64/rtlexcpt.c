/*
 * PROJECT:     LiberNT NT Library
 * LICENSE:     GPL-3.0 (https://spdx.org/licenses/GPL-3.0)
 * PURPOSE:     LoongArch64 user stack limits, exception frames, APCs and thread contexts
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntdll.h>
#include <loongarch64/except.h>

extern UCHAR KiUserExceptionDispatcher[];
extern UCHAR KiLaUserExceptionDispatcherEnd[];

VOID NTAPI RtlpGetStackLimits(PULONG_PTR LowLimit, PULONG_PTR HighLimit);

VOID
NTAPI
RtlpLaGetStackLimits(_Out_ PULONG_PTR Low, _Out_ PULONG_PTR High)
{
    RtlpGetStackLimits(Low, High);
}

static
NTSTATUS
RtlpLaReadUserContext(_Out_ PCONTEXT Destination, _In_ ULONG_PTR Source)
{
    _SEH2_TRY
    {
        RtlCopyMemory(Destination, (PVOID)Source, sizeof(*Destination));
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        _SEH2_YIELD(return _SEH2_GetExceptionCode());
    }
    _SEH2_END;

    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
RtlpLaUnwindSpecialFrame(
    _In_ ULONG_PTR ControlPc,
    _In_ ULONG_PTR Low,
    _In_ ULONG_PTR High,
    _Inout_ PCONTEXT Context)
{
    const ULONG_PTR RecordBytes = (sizeof(EXCEPTION_RECORD) + 15) & ~(ULONG_PTR)15;
    const ULONG Required = CONTEXT_CONTROL | CONTEXT_INTEGER;
    ULONG_PTR Saved = Context->Sp + RecordBytes;
    CONTEXT Interrupted;

    if (ControlPc < (ULONG_PTR)KiUserExceptionDispatcher ||
        ControlPc >= (ULONG_PTR)KiLaUserExceptionDispatcherEnd)
    {
        return STATUS_NOT_FOUND;
    }
    if ((Context->Sp & 15) || (Context->Sp < Low) || (Saved > High) || (High - Saved < sizeof(CONTEXT)) ||
        !NT_SUCCESS(RtlpLaReadUserContext(&Interrupted, Saved)) ||
        ((Interrupted.ContextFlags & Required) != Required) ||
        (Interrupted.Sp != Saved + sizeof(CONTEXT)) || !Interrupted.Pc || (Interrupted.Pc & 3))
    {
        return STATUS_BAD_STACK;
    }

    *Context = Interrupted;
    return STATUS_SUCCESS;
}

VOID
NTAPI
KiUserApcDispatcherWorker(
    _In_opt_ PVOID NormalContext,
    _In_opt_ PVOID SystemArgument1,
    _In_opt_ PVOID SystemArgument2,
    _In_ PCONTEXT Context,
    _In_ PVOID NormalRoutine)
{
    ((VOID (NTAPI *)(PVOID, PVOID, PVOID, PCONTEXT))NormalRoutine)(NormalContext, SystemArgument1, SystemArgument2,
                                                                   Context);
}

VOID
NTAPI
RtlInitializeContext(
    _Reserved_ HANDLE ProcessHandle,
    _Out_ PCONTEXT ThreadContext,
    _In_opt_ PVOID ThreadStartParam,
    _In_ PTHREAD_START_ROUTINE ThreadStartAddress,
    _In_ PINITIAL_TEB StackBase)
{
    UNREFERENCED_PARAMETER(ProcessHandle);

    RtlZeroMemory(ThreadContext, sizeof(*ThreadContext));
    ThreadContext->ContextFlags = CONTEXT_CONTROL | CONTEXT_INTEGER;
    ThreadContext->Pc = (ULONG_PTR)ThreadStartAddress;
    ThreadContext->Sp = ALIGN_DOWN_BY((ULONG_PTR)StackBase, 16);
    ThreadContext->Ra = (ULONG_PTR)RtlExitUserThread;
    ThreadContext->A0 = (ULONG_PTR)ThreadStartParam;
}

struct _TEB *
NtCurrentTeb(VOID)
{
    return (struct _TEB *)__builtin_thread_pointer();
}
