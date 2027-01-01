/*
 * PROJECT:     LiberNT NT User-Mode DLL
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Redirect an ARM64 thread to a routine
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntdll.h>

#define NDEBUG
#include <debug.h>

#define RTLP_REMOTE_CALL_FIRST_REGISTER 19

/* The routine finds its arguments from X19 on, the interrupted context at the stack pointer and the old PC in LR */
NTSTATUS
NTAPI
RtlpPrepareRemoteCall(
    _In_ HANDLE Process,
    _Inout_ PCONTEXT Context,
    _In_ PVOID CallSite,
    _In_ ULONG ArgumentCount,
    _In_reads_(ArgumentCount) PULONG_PTR Arguments,
    _In_ BOOLEAN PassContext,
    _In_ BOOLEAN AlreadySuspended)
{
    ULONG Register = RTLP_REMOTE_CALL_FIRST_REGISTER;
    ULONG64 Stack;
    NTSTATUS Status;
    ULONG Index;

    ASSERT(ArgumentCount <= 4);

    if (AlreadySuspended)
        Context->X[0] = STATUS_ALERTED;

    C_ASSERT(sizeof(CONTEXT) % 16 == 0);
    Stack = Context->Sp - sizeof(*Context);
    Status = NtWriteVirtualMemory(Process, (PVOID)Stack, Context, sizeof(*Context), NULL);
    if (!NT_SUCCESS(Status))
        return Status;

    if (PassContext)
        Context->X[Register++] = Stack;
    for (Index = 0; Index < ArgumentCount; Index++)
        Context->X[Register++] = Arguments[Index];

    Context->Sp = Stack;
    Context->Lr = Context->Pc;
    Context->Pc = (ULONG64)CallSite;
    return STATUS_SUCCESS;
}
