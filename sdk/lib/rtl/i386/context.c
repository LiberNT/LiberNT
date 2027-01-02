/*
 * PROJECT:     LiberNT Runtime Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Register contexts of x86 threads
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <rtl.h>

#define NDEBUG
#include <debug.h>

#define USER_CODE_SELECTOR 0x18
#define USER_DATA_SELECTOR 0x20
#define USER_TEB_SELECTOR 0x38
#define INTERRUPTS_ENABLED 0x200

/* The registers that say nothing get fixed values, and the system adds the privilege level to the selectors */
VOID
NTAPI
RtlInitializeContext(
    _In_ HANDLE ProcessHandle,
    _Out_ PCONTEXT ThreadContext,
    _In_opt_ PVOID ThreadStartParam,
    _In_ PTHREAD_START_ROUTINE ThreadStartAddress,
    _In_ PINITIAL_TEB StackBase)
{
    PVOID *Parameter = (PVOID *)StackBase - 1;

    ThreadContext->ContextFlags = CONTEXT_FULL;
    ThreadContext->Eax = 0;
    ThreadContext->Ebx = 1;
    ThreadContext->Ecx = 2;
    ThreadContext->Edx = 3;
    ThreadContext->Esi = 4;
    ThreadContext->Edi = 5;
    ThreadContext->Ebp = 0;
    ThreadContext->Eip = (ULONG)ThreadStartAddress;
    ThreadContext->Esp = (ULONG)(Parameter - 1);
    ThreadContext->EFlags = INTERRUPTS_ENABLED;
    ThreadContext->SegCs = USER_CODE_SELECTOR;
    ThreadContext->SegDs = USER_DATA_SELECTOR;
    ThreadContext->SegEs = USER_DATA_SELECTOR;
    ThreadContext->SegSs = USER_DATA_SELECTOR;
    ThreadContext->SegFs = USER_TEB_SELECTOR;
    ThreadContext->SegGs = 0;

    ZwWriteVirtualMemory(ProcessHandle, Parameter, &ThreadStartParam, sizeof(ThreadStartParam), NULL);
}

NTSTATUS
NTAPI
RtlQueueApcWow64Thread(
    _In_ HANDLE ThreadHandle,
    _In_ PKNORMAL_ROUTINE ApcRoutine,
    _In_opt_ PVOID NormalContext,
    _In_opt_ PVOID SystemArgument1,
    _In_opt_ PVOID SystemArgument2)
{
    return NtQueueApcThread(ThreadHandle, ApcRoutine, NormalContext, SystemArgument1, SystemArgument2);
}

BOOLEAN
NTAPI
RtlpGetCurrentProcessorNumberFast(
    _Out_ PPROCESSOR_NUMBER ProcessorNumber)
{
    UNREFERENCED_PARAMETER(ProcessorNumber);
    return FALSE;
}

BOOLEAN
NTAPI
RtlpIsProcessorFeaturePresentArch(
    _In_ ULONG ProcessorFeature,
    _Out_ PBOOLEAN Present)
{
    UNREFERENCED_PARAMETER(ProcessorFeature);
    UNREFERENCED_PARAMETER(Present);
    return FALSE;
}
