/*
 * PROJECT:     LiberNT Native API tests
 * LICENSE:     GPL-3.0 (https://spdx.org/licenses/GPL-3.0)
 * PURPOSE:     Dispatch first-chance user faults in the boot NTDLL
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <rtl.h>
#include <loongarch64/dispatch.h>

static ULONG_PTR
KiUserExecutableImage(ULONG_PTR Address)
{
    MEMORY_BASIC_INFORMATION Info;

    if (!NT_SUCCESS(ZwQueryVirtualMemory(NtCurrentProcess(),
                                         (PVOID)Address,
                                         MemoryBasicInformation,
                                         &Info,
                                         sizeof(Info),
                                         NULL)) ||
        Info.Type != MEM_IMAGE || Info.Protect != PAGE_EXECUTE_READ || Info.State != MEM_COMMIT)
    {
        return 0;
    }
    return (ULONG_PTR)Info.AllocationBase;
}

BOOLEAN
NTAPI
RtlDispatchException(PEXCEPTION_RECORD Exception, PCONTEXT Context)
{
    RTL_LA_DISPATCH_PREFIX Dispatcher = {0};
    RTL_LA_TABLE Table;
    RTL_LA_RECORD Record;
    CONTEXT Caller;
    ULONG_PTR Low, High;
    PTEB Teb = NtCurrentTeb();
    NTSTATUS Status;

    ASSERT(Exception != NULL);
    ASSERT(Context != NULL);
    Low = (ULONG_PTR)Teb->NtTib.StackLimit;
    High = (ULONG_PTR)Teb->NtTib.StackBase;
    Dispatcher.ControlPc = Context->Pc;
    Dispatcher.ImageBase = KiUserExecutableImage(Context->Pc);
    if (Exception->ExceptionAddress != (PVOID)Context->Pc ||
        !RtlpLaDispatchImage(Dispatcher.ImageBase, &Table))
    {
        return FALSE;
    }
    Dispatcher.FunctionEntry = RtlpLaFindFunction(&Table, Context->Pc, &Record);
    if (!Dispatcher.FunctionEntry || !Record.Handler ||
        KiUserExecutableImage(Table.Base + *Record.Handler) != Table.Base)
    {
        return FALSE;
    }
    Caller = *Context;
    Dispatcher.ContextRecord = &Caller;
    Status = RtlVirtualUnwind2(0,
                               Table.Base,
                               Context->Pc,
                               Dispatcher.FunctionEntry,
                               &Caller,
                               NULL,
                               &Dispatcher.HandlerData,
                               &Dispatcher.EstablisherFrame,
                               NULL,
                               &Low,
                               &High,
                               &Dispatcher.LanguageHandler,
                               0);
    if (NT_SUCCESS(Status) && Dispatcher.LanguageHandler && Dispatcher.HandlerData == Record.Handler + 1)
    {
        EXCEPTION_DISPOSITION Disposition;

        ASSERT(Dispatcher.EstablisherFrame == Caller.Sp);
        Disposition = Dispatcher.LanguageHandler(Exception,
                                                 (PVOID)Caller.Sp,
                                                 Context,
                                                 &Dispatcher);
        return Disposition == ExceptionContinueExecution && !(Exception->ExceptionFlags & EXCEPTION_NONCONTINUABLE);
    }
    return FALSE;
}

VOID
NTAPI
KiUserExceptionDispatcher(PEXCEPTION_RECORD Exception, PCONTEXT Context)
{
    if (RtlDispatchException(Exception, Context))
        ZwContinue(Context, FALSE);
    /* The probe has no second-chance debugger. An unhandled fault fails the boot. */
    __builtin_trap();
}

ULONG
NTAPI
RtlWalkFrameChain(PVOID *Callers, ULONG Count, ULONG Flags)
{
    ULONG Index, Written = 0, Skip = Flags >> RTL_STACK_WALKING_MODE_FRAMES_TO_SKIP_SHIFT;
    PTEB Teb = NtCurrentTeb();
    ULONG_PTR Low = (ULONG_PTR)Teb->NtTib.StackLimit;
    ULONG_PTR High = (ULONG_PTR)Teb->NtTib.StackBase;
    CONTEXT Context;

    if (!Callers || Skip >= Count || (Flags & ((1u << RTL_STACK_WALKING_MODE_FRAMES_TO_SKIP_SHIFT) - 1)))
        return 0;
    RtlCaptureContext(&Context);
    for (Index = 0; Index < Count; ++Index)
    {
        ULONG_PTR Pc = Context.Pc, Sp = Context.Sp;
        RTL_LA_TABLE Table;
        RTL_LA_RECORD Record;
        PRUNTIME_FUNCTION Function;
        NTSTATUS Status;

        if (Context.ContextFlags & CONTEXT_UNWOUND_TO_CALL)
        {
            if (Pc < sizeof(ULONG))
                break;
            Pc -= sizeof(ULONG);
        }
        if (!RtlpLaDispatchImage(KiUserExecutableImage(Pc), &Table))
            break;
        Function = RtlpLaFindFunction(&Table, Pc, &Record);
        if (!Function)
            break;
        Status = RtlVirtualUnwind2(0,
                                   Table.Base,
                                   Pc,
                                   Function,
                                   &Context,
                                   NULL,
                                   NULL,
                                   NULL,
                                   NULL,
                                   &Low,
                                   &High,
                                   NULL,
                                   0);
        if (!NT_SUCCESS(Status) || Context.Sp <= Sp || !Context.Pc || (Context.Pc & 3))
            break;
        if (Index >= Skip)
            Callers[Written++] = (PVOID)Context.Pc;
    }
    return Written;
}

/* The probe has no attached debugger or kernel debug service transport. */
ULONG
NTAPI
DebugService(ULONG Service, PVOID First, PVOID Second, PVOID Third, PVOID Fourth)
{
    UNREFERENCED_PARAMETER(Service);
    UNREFERENCED_PARAMETER(First);
    UNREFERENCED_PARAMETER(Second);
    UNREFERENCED_PARAMETER(Third);
    UNREFERENCED_PARAMETER(Fourth);
    ASSERT(!NtCurrentPeb()->BeingDebugged);
    ASSERT(!(SharedUserData->KdDebuggerEnabled & 1));
    return STATUS_DEBUGGER_INACTIVE;
}
