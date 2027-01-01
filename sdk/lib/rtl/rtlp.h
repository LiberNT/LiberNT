/*
 * PROJECT:     LiberNT Runtime Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Private declarations of the runtime library
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include "raise.h"

#ifndef RTLP_RAISE_CONTEXT_FLAGS
#define RTLP_RAISE_CONTEXT_FLAGS CONTEXT_FULL
#endif

#define TAG_USTR 'RTSU'
#define TAG_ASTR 'RTSA'
#define TAG_OSTR 'RTSO'

#define RTL_DEBUG_PRINT_UNFILTERED MAXULONG
#define RTLP_MAX_RESOURCE_LANGUAGES 20

#define ROUND_DOWN(Value, Alignment) (((ULONG_PTR)(Value)) & ~((ULONG_PTR)(Alignment) - 1))
#define ROUND_UP(Value, Alignment) ROUND_DOWN((ULONG_PTR)(Value) + (Alignment) - 1, Alignment)
#define RVA(Base, Offset) ((PVOID)((PUCHAR)(Base) + (Offset)))

#if DBG
#define PAGED_CODE_RTL() CHECK_PAGED_CODE_RTL(__FILE__, __LINE__)
#else
#define PAGED_CODE_RTL()
#endif

#define RtlpAllocateStringMemory(Bytes, Tag) RtlpAllocateMemory(Bytes, Tag)
#define RtlpFreeStringMemory(Memory, Tag) RtlpFreeMemory(Memory, Tag)

typedef struct _RTL_BITMAP64
{
    ULONG64 SizeOfBitMap;
    PULONG64 Buffer;
} RTL_BITMAP64, *PRTL_BITMAP64;

typedef struct _RTL_BITMAP_RUN64
{
    ULONG64 StartingIndex;
    ULONG64 NumberOfBits;
} RTL_BITMAP_RUN64, *PRTL_BITMAP_RUN64;

typedef BOOLEAN
(NTAPI *PRTLP_DISPATCH_EXCEPTION_HOOK)(
    _In_ PEXCEPTION_RECORD ExceptionRecord,
    _Inout_ PCONTEXT ContextRecord,
    _Out_ PBOOLEAN Handled);

typedef VOID
(NTAPI *PRTLP_THREADPOOL_CALLBACK_DISPATCHER)(
    _In_ PVOID Callback,
    _In_ ULONG_PTR Argument0,
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2,
    _In_ ULONG_PTR Argument3,
    _In_ ULONG_PTR Argument4);

/* The environment (ntdll, the kernel or the boot loader) provides the routines up to the next section. */
VOID
FASTCALL
CHECK_PAGED_CODE_RTL(
    _In_ char *File,
    _In_ int Line);

PVOID
NTAPI
    RtlpAllocateMemory(
    _In_ SIZE_T Bytes,
    _In_ ULONG Tag);

VOID
NTAPI
    RtlpFreeMemory(
    _In_ PVOID Memory,
    _In_ ULONG Tag);

NTSTATUS
NTAPI
RtlpSafeCopyMemory(
    _Out_writes_bytes_all_(Length) VOID UNALIGNED *Destination,
    _In_reads_bytes_(Length) CONST VOID UNALIGNED *Source,
    _In_ SIZE_T Length);

NTSTATUS
NTAPI
RtlpAllocateExecutableMemory(
    _Inout_ PVOID *BaseAddress,
    _Inout_ PSIZE_T Size,
    _In_ ULONG AllocationType);

NTSTATUS
NTAPI
RtlpProtectExecutableMemory(
    _Inout_ PVOID *BaseAddress,
    _Inout_ PSIZE_T Size,
    _In_ ULONG NewProtection,
    _Out_ PULONG OldProtection);

NTSTATUS
NTAPI
RtlpFreeExecutableMemory(
    _Inout_ PVOID *BaseAddress,
    _Inout_ PSIZE_T Size,
    _In_ ULONG FreeType);

KPROCESSOR_MODE
NTAPI
RtlpGetMode(VOID);

ULONG
NTAPI
RtlpGetRandomSeed(VOID);

ULONG
NTAPI
RtlGetTickCount(VOID);
#define NtGetTickCount RtlGetTickCount

BOOLEAN
NTAPI
RtlpCheckForActiveDebugger(VOID);

BOOLEAN
NTAPI
RtlpWaitCouldDeadlock(VOID);

NTSTATUS
NTAPI
RtlInitializeHeapLock(
    _Inout_ PHEAP_LOCK *Lock);

NTSTATUS
NTAPI
RtlDeleteHeapLock(
    _Inout_ PHEAP_LOCK Lock);

NTSTATUS
NTAPI
RtlEnterHeapLock(
    _Inout_ PHEAP_LOCK Lock,
    _In_ BOOLEAN Exclusive);

NTSTATUS
NTAPI
RtlLeaveHeapLock(
    _Inout_ PHEAP_LOCK Lock);

VOID
NTAPI
RtlpSetHeapParameters(
    _Inout_ PRTL_HEAP_PARAMETERS Parameters);

BOOLEAN
NTAPI
RtlpInitializeTraceLock(
    _Inout_ PRTL_TRACE_DATABASE Database);

VOID
NTAPI
RtlpDeleteTraceLock(
    _Inout_ PRTL_TRACE_DATABASE Database);

VOID
NTAPI
RtlpAcquireTraceLock(
    _Inout_ PRTL_TRACE_DATABASE Database);

VOID
NTAPI
RtlpReleaseTraceLock(
    _Inout_ PRTL_TRACE_DATABASE Database);

PVOID
NTAPI
RtlpAllocateTraceMemory(
    _In_ ULONG Flags,
    _In_ ULONG Tag,
    _Inout_ PSIZE_T Size);

VOID
NTAPI
RtlpFreeTraceMemory(
    _In_ PVOID Memory,
    _In_ ULONG Tag);

ULONG
NTAPI
RtlpTraceDatabaseFlags(
    _In_ ULONG Flags);

ULONG
NTAPI
RtlpTraceTableOffset(VOID);

BOOLEAN
NTAPI
RtlpDebugPrintWanted(VOID);

NTSTATUS
NTAPI
RtlpDebugPrint(
    _In_ PSTRING DebugString,
    _In_ ULONG ComponentId,
    _In_ ULONG Level);

BOOLEAN
NTAPI
RtlpKernelDebuggerEnabled(VOID);

BOOLEAN
NTAPI
RtlpHandleDpcStackException(
    _In_ PEXCEPTION_REGISTRATION_RECORD RegistrationFrame,
    _In_ ULONG_PTR RegistrationFrameEnd,
    _Inout_ PULONG_PTR StackLow,
    _Inout_ PULONG_PTR StackHigh);

VOID
NTAPI
RtlpCheckLogException(
    _In_ PEXCEPTION_RECORD ExceptionRecord,
    _In_ PCONTEXT ContextRecord,
    _In_ PVOID ContextData,
    _In_ ULONG Size);

VOID
NTAPI
RtlpGetStackLimits(
    _Out_ PULONG_PTR LowLimit,
    _Out_ PULONG_PTR HighLimit);

BOOLEAN
NTAPI
RtlpHandleDpcStackException(
    _In_ PEXCEPTION_REGISTRATION_RECORD RegistrationFrame,
    _In_ ULONG_PTR RegistrationFrameEnd,
    _Inout_ PULONG_PTR StackLow,
    _Inout_ PULONG_PTR StackHigh);

ULONG
RtlpAddDefaultResourceLanguages(
    _Inout_updates_(RTLP_MAX_RESOURCE_LANGUAGES) PUSHORT Languages,
    _In_ ULONG Count,
    _In_ USHORT Language);

NTSTATUS
RtlpFindResourceEntry(
    _In_ PVOID BaseAddress,
    _In_ PLDR_RESOURCE_INFO Info,
    _In_ ULONG Level,
    _Out_ PVOID *Resource,
    _In_ BOOLEAN WantDirectory,
    _Out_opt_ PULONG Language);

PVOID
NTAPI
RtlpGetResourceModuleForEntry(
    _In_ PVOID BaseAddress,
    _In_ PVOID Entry);

VOID
NTAPI
LdrpInitializeProcessCompat(
    _In_ PVOID ActivationContext,
    _Inout_ PVOID *ShimData);

/* codepagetable.c, boot/loadertext.c */
WCHAR
NTAPI
RtlpUpcaseUnicodeChar(
    _In_ WCHAR Source);

WCHAR
NTAPI
RtlpDowncaseUnicodeChar(
    _In_ WCHAR Source);

VOID
NTAPI
RtlpSetNlsTables(
    _In_ PUSHORT AnsiTableBase,
    _In_ PUSHORT OemTableBase,
    _In_ PUSHORT CaseTableBase);

/* debugprint.c */
NTSTATUS
NTAPI
RtlpPrintDebugMessage(
    _In_z_ PCCH Prefix,
    _In_ ULONG ComponentId,
    _In_ ULONG Level,
    _In_z_ PCCH Format,
    _In_ va_list Arguments,
    _In_ BOOLEAN BreakOnControlC);

/* imageresource.c */
ULONG
RtlpAddResourceLanguage(
    _Inout_updates_(RTLP_MAX_RESOURCE_LANGUAGES) PUSHORT Languages,
    _In_ ULONG Count,
    _In_ USHORT Language);

NTSTATUS
LdrpFindModuleResourceEntry(
    _In_ PVOID BaseAddress,
    _In_ PLDR_RESOURCE_INFO Info,
    _In_ ULONG Level,
    _Out_ PVOID *Resource,
    _In_ BOOLEAN WantDirectory,
    _Out_opt_ PULONG Language);

/* registrykeys.c */
NTSTATUS
NTAPI
RtlpBuildRegistryPath(
    _In_ ULONG RelativeTo,
    _In_opt_ PCWSTR Path,
    _Out_ PUNICODE_STRING FullPath);

VOID
NTAPI
RtlpFreeRegistryPath(
    _Inout_ PUNICODE_STRING FullPath);

/* sectoken.c */
NTSTATUS
NTAPI
RtlpSecurityQueryToken(
    _In_opt_ HANDLE Token,
    _In_ TOKEN_INFORMATION_CLASS Class,
    _Out_ PVOID *Information);

NTSTATUS
NTAPI
RtlpSecurityCheckPrivilege(
    _In_opt_ HANDLE Token,
    _In_ ULONG Privilege);

NTSTATUS
NTAPI
RtlpSecurityValidateOwner(
    _In_opt_ HANDLE Token,
    _In_ PSID Owner);

/* sxsmanifest.c */
NTSTATUS
NTAPI
RtlpValidateSxsManifest(
    _In_reads_(Length) PCWSTR Text,
    _In_ SIZE_T Length,
    _In_ BOOLEAN Utf16Source,
    _In_ BOOLEAN ApplicationManifest);

/* threadpool.c */
VOID
NTAPI
RtlpSetThreadpoolCallbackDispatcher(
    _In_opt_ PRTLP_THREADPOOL_CALLBACK_DISPATCHER Dispatcher);

VOID
NTAPI
RtlpCallWaitOrTimerCallback(
    _In_ WAITORTIMERCALLBACKFUNC Callback,
    _In_opt_ PVOID Context,
    _In_ BOOLEAN TimerOrWaitFired);

VOID
NTAPI
RtlpCallWorkItemCallback(
    _In_ WORKERCALLBACKFUNC Callback,
    _In_opt_ PVOID Context);

/* vectoredhandlers.c */
BOOLEAN
NTAPI
    RtlCallVectoredExceptionHandlers(
    _In_ PEXCEPTION_RECORD ExceptionRecord,
    _In_ PCONTEXT Context);

VOID
NTAPI
    RtlCallVectoredContinueHandlers(
    _In_ PEXCEPTION_RECORD ExceptionRecord,
    _In_ PCONTEXT Context);

/* Every architecture provides the routines below. */
ULONG
NTAPI
DebugService(
    _In_ ULONG Service,
    _In_ PVOID Argument1,
    _In_ PVOID Argument2,
    _In_ PVOID Argument3,
    _In_ PVOID Argument4);

VOID
NTAPI
DebugService2(
    _In_opt_ PVOID Argument1,
    _In_opt_ PVOID Argument2,
    _In_ ULONG Service);

BOOLEAN
NTAPI
RtlpGetCurrentProcessorNumberFast(
    _Out_ PPROCESSOR_NUMBER ProcessorNumber);

BOOLEAN
NTAPI
RtlpIsProcessorFeaturePresentArch(
    _In_ ULONG ProcessorFeature,
    _Out_ PBOOLEAN Present);

#if defined(RTLP_RAISE_EXCEPTION_NEEDS_CALLER_CONTEXT) || defined(RTLP_RAISE_STATUS_NEEDS_CALLER_CONTEXT)
/* Advance a captured context to the caller of the routine that captured it. */
VOID
NTAPI
RtlpStepContextToCaller(
    _Inout_ PCONTEXT Context);
#endif

#if defined(RTLP_EXECUTE_HANDLER_TAKES_ROUTINE)
EXCEPTION_DISPOSITION
NTAPI
RtlpExecuteHandlerForException(
    _Inout_ PEXCEPTION_RECORD ExceptionRecord,
    _In_ PVOID EstablisherFrame,
    _Inout_ PCONTEXT ContextRecord,
    _Inout_ PDISPATCHER_CONTEXT DispatcherContext,
    _In_ PEXCEPTION_ROUTINE ExceptionRoutine);

EXCEPTION_DISPOSITION
NTAPI
RtlpExecuteHandlerForUnwind(
    _Inout_ PEXCEPTION_RECORD ExceptionRecord,
    _In_ PVOID EstablisherFrame,
    _Inout_ PCONTEXT ContextRecord,
    _Inout_ PDISPATCHER_CONTEXT DispatcherContext,
    _In_ PEXCEPTION_ROUTINE ExceptionRoutine);

EXCEPTION_DISPOSITION
NTAPI
RtlpExceptionHandler(
    _In_ PEXCEPTION_RECORD ExceptionRecord,
    _In_ PVOID EstablisherFrame,
    _Inout_ PCONTEXT ContextRecord,
    _Inout_ PVOID DispatcherContext);

EXCEPTION_DISPOSITION
NTAPI
RtlpUnwindHandler(
    _In_ PEXCEPTION_RECORD ExceptionRecord,
    _In_ PVOID EstablisherFrame,
    _Inout_ PCONTEXT ContextRecord,
    _Inout_ PVOID DispatcherContext);
#else
EXCEPTION_DISPOSITION
NTAPI
RtlpExecuteHandlerForUnwind(
    _Inout_ PEXCEPTION_RECORD ExceptionRecord,
    _In_ PVOID EstablisherFrame,
    _Inout_ PCONTEXT ContextRecord,
    _In_ PVOID DispatcherContext);
#endif

extern PRTLP_DISPATCH_EXCEPTION_HOOK RtlpDispatchExceptionHook;
