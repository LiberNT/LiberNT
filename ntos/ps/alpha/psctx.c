#include <ntifs.h>
#include <ndk/ketypes.h>
#include <ndk/rtlfuncs.h>
#include <internal/alpha/ke.h>

typedef struct _GET_SET_CTX_CONTEXT
{
    KAPC Apc;
    KEVENT Event;
    KPROCESSOR_MODE Mode;
    NTSTATUS Status;
    PVOID XState;
    CONTEXT Context;
} GET_SET_CTX_CONTEXT, *PGET_SET_CTX_CONTEXT;

extern PVOID PspSystemDllEntryPoint;
extern PVOID PspSystemDllBase;
extern int KiAlphaContextToTrap(const CONTEXT *, KTRAP_FRAME *, uint32_t, int);
extern VOID NTAPI KiInitializeUserApc(
    PKEXCEPTION_FRAME ExceptionFrame,
    PKTRAP_FRAME Frame,
    PKNORMAL_ROUTINE NormalRoutine,
    PVOID NormalContext,
    PVOID SystemArgument1,
    PVOID SystemArgument2);

VOID NTAPI PspGetOrSetContextKernelRoutine(
    PKAPC Apc,
    PKNORMAL_ROUTINE *NormalRoutine,
    PVOID *NormalContext,
    PVOID *SystemArgument1,
    PVOID *SystemArgument2)
{
    PGET_SET_CTX_CONTEXT Request = CONTAINING_RECORD(Apc, GET_SET_CTX_CONTEXT, Apc);
    PKTHREAD Thread = (PKTHREAD)Apc->SystemArgument2;
    PKTRAP_FRAME Frame = Thread ? Thread->TrapFrame : NULL;
    UNREFERENCED_PARAMETER(NormalRoutine);
    UNREFERENCED_PARAMETER(NormalContext);
    UNREFERENCED_PARAMETER(SystemArgument1);
    UNREFERENCED_PARAMETER(SystemArgument2);
    if (!Thread || Thread != KeGetCurrentThread())
    {
        Request->Status = STATUS_INVALID_PARAMETER;
        KeSetEvent(&Request->Event, IO_NO_INCREMENT, FALSE);
        return;
    }
    if (Request->Mode == UserMode)
    {
        while (Frame && !(Frame->Pal.Ps & 8))
            Frame = Frame->Previous;
    }
    if (!Frame)
    {
        Request->Status = STATUS_INVALID_DEVICE_STATE;
        KeSetEvent(&Request->Event, IO_NO_INCREMENT, FALSE);
        return;
    }
    if (!(Request->Context.ContextFlags & CONTEXT_ALPHA) ||
        (Request->Context.ContextFlags & ~CONTEXT_FULL))
    {
        Request->Status = STATUS_INVALID_PARAMETER;
        KeSetEvent(&Request->Event, IO_NO_INCREMENT, FALSE);
        return;
    }
    if (Apc->SystemArgument1)
    {
        if (!KiAlphaContextToTrap(&Request->Context, Frame,
            Request->Context.ContextFlags, Request->Mode != KernelMode))
        {
            Request->Status = STATUS_INVALID_PARAMETER;
            KeSetEvent(&Request->Event, IO_NO_INCREMENT, FALSE);
            return;
        }
        Frame->Pal.Pc = Frame->Context.Fir;
        Frame->Pal.Gp = Frame->Context.IntGp;
        if (Frame->Pal.Ps & 8) Frame->UserSp = Frame->Context.IntSp;
    }
    else KeTrapFrameToContext(Frame, NULL, &Request->Context);
    Request->Status = STATUS_SUCCESS;
    KeSetEvent(&Request->Event, IO_NO_INCREMENT, FALSE);
}

VOID NTAPI PsArchInitializeUserThreadContext(
    PCONTEXT Context,
    PVOID ThreadStart,
    PVOID StartRoutine,
    PVOID Argument,
    PVOID StackBase)
{
    RtlZeroMemory(Context, sizeof(*Context));
    Context->ContextFlags = CONTEXT_FULL;
    Context->Fir = (ULONG64)(ULONG_PTR)ThreadStart;
    Context->IntT12 = (ULONG64)(ULONG_PTR)ThreadStart;
    Context->IntV0 = (ULONG64)(ULONG_PTR)StartRoutine;
    Context->IntA0 = (ULONG64)(ULONG_PTR)StartRoutine;
    Context->IntA1 = (ULONG64)(ULONG_PTR)Argument;
    Context->IntSp = (ULONG64)(ULONG_PTR)StackBase & ~UINT64_C(15);
    Context->Psr = 8;
}

NTSTATUS NTAPI PspArchCopyLiveWow64Context(
    PETHREAD Thread,
    PWOW64_CONTEXT Context,
    BOOLEAN SetContext)
{
    UNREFERENCED_PARAMETER(Thread);
    UNREFERENCED_PARAMETER(Context);
    UNREFERENCED_PARAMETER(SetContext);
    return STATUS_NOT_FOUND;
}

NTSTATUS NTAPI PspArchCopyWow64DebugRegisters(
    PETHREAD Thread,
    PWOW64_CONTEXT Context,
    BOOLEAN SetContext)
{
    UNREFERENCED_PARAMETER(Thread);
    UNREFERENCED_PARAMETER(Context);
    UNREFERENCED_PARAMETER(SetContext);
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI PspArchCaptureXStateContext(
    PCONTEXT Context,
    ULONG ContextFlags,
    KPROCESSOR_MODE PreviousMode,
    BOOLEAN SetContext,
    PVOID *XState)
{
    UNREFERENCED_PARAMETER(Context);
    UNREFERENCED_PARAMETER(ContextFlags);
    UNREFERENCED_PARAMETER(PreviousMode);
    UNREFERENCED_PARAMETER(SetContext);
    *XState = NULL;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI PspArchCompleteXStateContext(
    PVOID XState,
    BOOLEAN CopyOut)
{
    UNREFERENCED_PARAMETER(XState);
    UNREFERENCED_PARAMETER(CopyOut);
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI PspArchSetInstrumentationCallback(
    PEPROCESS Process,
    PVOID Information,
    ULONG Length,
    KPROCESSOR_MODE PreviousMode)
{
    UNREFERENCED_PARAMETER(Process);
    UNREFERENCED_PARAMETER(Information);
    UNREFERENCED_PARAMETER(Length);
    UNREFERENCED_PARAMETER(PreviousMode);
    return STATUS_INVALID_INFO_CLASS;
}

VOID NTAPI PspArchInitializeUserThreadStartup(
    PKEXCEPTION_FRAME ExceptionFrame,
    PKTRAP_FRAME TrapFrame)
{
    if (PspSystemDllEntryPoint)
    {
        KiInitializeUserApc(ExceptionFrame,
                            TrapFrame,
                            (PKNORMAL_ROUTINE)PspSystemDllEntryPoint,
                            NULL,
                            PspSystemDllBase,
                            NULL);
    }
}

BOOLEAN
NTAPI
PsArchGetWow64StartContext(
    _In_ PCONTEXT Context,
    _Out_ PULONG Eip,
    _Out_ PULONG Eax,
    _Out_ PULONG Ebx,
    _Out_ PULONG Esp)
{
    UNREFERENCED_PARAMETER(Context);
    if (Eip) *Eip = 0;
    if (Eax) *Eax = 0;
    if (Ebx) *Ebx = 0;
    if (Esp) *Esp = 0;
    return FALSE;
}

PVOID
NTAPI
PsArchGetUserThreadStartRoutine(
    _In_ PCONTEXT Context)
{
    return (PVOID)(ULONG_PTR)Context->IntA0;
}

BOOLEAN
NTAPI
PspArchManagesExecutableWrites(VOID)
{
    return FALSE;
}
