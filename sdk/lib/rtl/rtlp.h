/*
 * COPYRIGHT:       See COPYING in the top level directory
 * PROJECT:         ReactOS System Libraries
 * FILE:            lib/rtl/rtlp.h
 * PURPOSE:         Run-Time Libary Internal Header
 * PROGRAMMER:      Alex Ionescu
 */

/* INCLUDES ******************************************************************/

#if defined(_M_AMD64)
#include "amd64/raise.h"
#elif defined(_M_ARM64)
#include "arm64/raise.h"
#elif defined(_M_RISCV64)
#include "riscv64/raise.h"
#elif defined(_M_ARM)
#include "arm/raise.h"
#elif defined(_M_PPC)
#include "ppc/raise.h"
#endif

#if defined(RTLP_RAISE_EXCEPTION_NEEDS_CALLER_CONTEXT) || defined(RTLP_RAISE_STATUS_NEEDS_CALLER_CONTEXT)
/* Advance a captured context to the caller of the routine that captured it. */
VOID
NTAPI
RtlpStepContextToCaller(_Inout_ PCONTEXT Context);
#endif

/* PAGED_CODE equivalent for user-mode RTL */
#if DBG
extern VOID FASTCALL CHECK_PAGED_CODE_RTL(char *file, int line);
#define PAGED_CODE_RTL() CHECK_PAGED_CODE_RTL(__FILE__, __LINE__)
#else
#define PAGED_CODE_RTL()
#endif

#if defined(_PPC_) && defined(__BIG_ENDIAN__)
#define SWAPD(x) ((((x)&0xff)<<24)|(((x)&0xff00)<<8)|(((x)>>8)&0xff00)|(((x)>>24)&0xff))
#define SWAPW(x) ((((x)&0xff)<<8)|(((x)>>8)&0xff))
#define SWAPQ(x) ((SWAPD((x)&0xffffffff) << 32) | (SWAPD((x)>>32)))
#else
#define SWAPD(x) (x)
#define SWAPW(x) (x)
#define SWAPQ(x) (x)
#endif

#define ROUND_DOWN(n, align) \
    (((ULONG_PTR)(n)) & ~((ULONG_PTR)(align) - 1))

#define ROUND_UP(n, align) \
    ROUND_DOWN(((ULONG_PTR)(n)) + (align) - 1, (align))

#define RVA(m, b) ((PVOID)((ULONG_PTR)(b) + (ULONG_PTR)(m)))

extern PVOID MmHighestUserAddress;

NTSTATUS
NTAPI
RtlpSafeCopyMemory(
   _Out_writes_bytes_all_(Length) VOID UNALIGNED *Destination,
   _In_reads_bytes_(Length) CONST VOID UNALIGNED *Source,
   _In_ SIZE_T Length);

NTSTATUS
NTAPI
RtlpValidateSxsManifest(
    _In_reads_(Length) PCWSTR Text,
    _In_ SIZE_T Length,
    _In_ BOOLEAN Utf16Source,
    _In_ BOOLEAN ApplicationManifest);

#ifdef _M_RISCV64
/* Environment hooks for exception dispatch and unwinding. The reader must
 * not rely on SEH: it runs inside the dispatcher itself. */
NTSTATUS NTAPI RtlpRiscv64ReadMemory(PVOID Destination, const VOID *Source, SIZE_T Length);
DECLSPEC_NORETURN VOID NTAPI RtlpRiscv64RaiseFatal(NTSTATUS Status);
NTSTATUS NTAPI RtlpRiscv64UnwindUserException(ULONG_PTR ControlPc,
    ULONG_PTR StackLow, ULONG_PTR StackHigh, PCONTEXT Context);
VOID NTAPI RtlpRiscv64PrepareContextRestore(PCONTEXT Context);
#endif

#ifndef _BLDR_

VOID
NTAPI
RtlpGetStackLimits(PULONG_PTR LowLimit,
                   PULONG_PTR HighLimit);

#ifdef _M_IX86

PEXCEPTION_REGISTRATION_RECORD
NTAPI
RtlpGetExceptionList(VOID);

VOID
NTAPI
RtlpSetExceptionList(PEXCEPTION_REGISTRATION_RECORD NewExceptionList);

#endif /* _M_IX86 */

/* For heap.c */
VOID
NTAPI
RtlpSetHeapParameters(IN PRTL_HEAP_PARAMETERS Parameters);

/* For vectoreh.c */
BOOLEAN
NTAPI
RtlCallVectoredExceptionHandlers(
    IN PEXCEPTION_RECORD ExceptionRecord,
    IN PCONTEXT Context
);

VOID
NTAPI
RtlCallVectoredContinueHandlers(
    IN PEXCEPTION_RECORD ExceptionRecord,
    IN PCONTEXT Context
);

#ifdef _M_IX86
typedef struct _DISPATCHER_CONTEXT
{
    PEXCEPTION_REGISTRATION_RECORD RegistrationPointer;
} DISPATCHER_CONTEXT, *PDISPATCHER_CONTEXT;
#endif

#endif /* !_BLDR_ */

/* These provide support for sharing code between User and Kernel RTL */
PVOID
NTAPI
RtlpAllocateMemory(
    SIZE_T Bytes,
    ULONG Tag);

VOID
NTAPI
RtlpFreeMemory(
    PVOID Mem,
    ULONG Tag);

#ifndef _BLDR_

typedef VOID (NTAPI *PRTLP_THREADPOOL_CALLBACK_DISPATCHER)(PVOID Callback, ULONG_PTR Argument0, ULONG_PTR Argument1, ULONG_PTR Argument2, ULONG_PTR Argument3, ULONG_PTR Argument4);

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

NTSTATUS
NTAPI
RtlWaitOnAddress(
    _In_ const VOID *Address,
    _In_ const VOID *CompareAddress,
    _In_ SIZE_T AddressSize,
    _In_opt_ const LARGE_INTEGER *Timeout);

VOID
NTAPI
RtlWakeAddressAll(
    _In_ const VOID *Address);

KPROCESSOR_MODE
NTAPI
RtlpGetMode(VOID);

ULONG
NTAPI
RtlpGetRandomSeed(VOID);

ULONG
NTAPI
RtlpTraceTableOffset(VOID);

ULONG
NTAPI
RtlpTraceDatabaseFlags(
    _In_ ULONG Flags);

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

NTSTATUS
NTAPI
RtlpAllocateExecutableMemory(
    _Inout_ PVOID *BaseAddress,
    _Inout_ PSIZE_T Size,
    _In_ ULONG AllocationType);

NTSTATUS
NTAPI
RtlpFreeExecutableMemory(
    _Inout_ PVOID *BaseAddress,
    _Inout_ PSIZE_T Size,
    _In_ ULONG FreeType);

NTSTATUS
NTAPI
RtlpProtectExecutableMemory(
    _Inout_ PVOID *BaseAddress,
    _Inout_ PSIZE_T Size,
    _In_ ULONG NewProtection,
    _Out_ PULONG OldProtection);

BOOLEAN
NTAPI
RtlpCaptureStackLimits(
    IN ULONG_PTR Ebp,
    IN ULONG_PTR *StackBegin,
    IN ULONG_PTR *StackEnd
);

/* For heap.c and heappage.c */
NTSTATUS
NTAPI
RtlDeleteHeapLock(IN OUT PHEAP_LOCK Lock);

NTSTATUS
NTAPI
RtlEnterHeapLock(IN OUT PHEAP_LOCK Lock, IN BOOLEAN Exclusive);

BOOLEAN
NTAPI
RtlTryEnterHeapLock(IN OUT PHEAP_LOCK Lock, IN BOOLEAN Exclusive);

NTSTATUS
NTAPI
RtlInitializeHeapLock(IN OUT PHEAP_LOCK *Lock);

NTSTATUS
NTAPI
RtlLeaveHeapLock(IN OUT PHEAP_LOCK Lock);

BOOLEAN
NTAPI
RtlpCheckForActiveDebugger(VOID);

BOOLEAN
NTAPI
RtlpWaitCouldDeadlock(VOID);

BOOLEAN
NTAPI
RtlpKernelDebuggerEnabled(VOID);

typedef BOOLEAN (NTAPI *PRTLP_DISPATCH_EXCEPTION_HOOK)(PEXCEPTION_RECORD ExceptionRecord,
                                                        PCONTEXT ContextRecord,
                                                        PBOOLEAN Handled);

extern PRTLP_DISPATCH_EXCEPTION_HOOK RtlpDispatchExceptionHook;

BOOLEAN
NTAPI
RtlpHandleDpcStackException(IN PEXCEPTION_REGISTRATION_RECORD RegistrationFrame,
                            IN ULONG_PTR RegistrationFrameEnd,
                            IN OUT PULONG_PTR StackLow,
                            IN OUT PULONG_PTR StackHigh);

#endif /* !_BLDR_ */

#define RtlpAllocateStringMemory RtlpAllocateMemory
#define RtlpFreeStringMemory     RtlpFreeMemory

#ifndef _BLDR_

ULONG
NTAPI
RtlGetTickCount(VOID);
#define NtGetTickCount RtlGetTickCount

/* debugprint.c */
#define RTL_DEBUG_PRINT_UNFILTERED MAXULONG

NTSTATUS
NTAPI
RtlpPrintDebugMessage(
    _In_z_ PCCH Prefix,
    _In_ ULONG ComponentId,
    _In_ ULONG Level,
    _In_z_ PCCH Format,
    _In_ va_list Arguments,
    _In_ BOOLEAN BreakOnControlC
);

BOOLEAN
NTAPI
RtlpDebugPrintWanted(VOID);

NTSTATUS
NTAPI
RtlpDebugPrint(
    _In_ PSTRING DebugString,
    _In_ ULONG ComponentId,
    _In_ ULONG Level
);

/* i386/except.S */

#ifdef _M_IX86
EXCEPTION_DISPOSITION
NTAPI
RtlpExecuteHandlerForException(PEXCEPTION_RECORD ExceptionRecord,
                               PEXCEPTION_REGISTRATION_RECORD RegistrationFrame,
                               PCONTEXT Context,
                               PVOID DispatcherContext,
                               PEXCEPTION_ROUTINE ExceptionHandler);

EXCEPTION_DISPOSITION
NTAPI
RtlpExecuteHandlerForUnwind(PEXCEPTION_RECORD ExceptionRecord,
                            PEXCEPTION_REGISTRATION_RECORD RegistrationFrame,
                            PCONTEXT Context,
                            PVOID DispatcherContext,
                            PEXCEPTION_ROUTINE ExceptionHandler);
#elif !defined(RTLP_EXECUTE_HANDLER_TAKES_ROUTINE)
EXCEPTION_DISPOSITION
NTAPI
RtlpExecuteHandlerForUnwind(_Inout_ struct _EXCEPTION_RECORD *ExceptionRecord, _In_ PVOID EstablisherFrame, _Inout_ struct _CONTEXT *ContextRecord, _In_ PVOID DispatcherContext);

#endif

/* <arch>/except_asm.S */

#ifdef RTLP_EXECUTE_HANDLER_TAKES_ROUTINE
EXCEPTION_DISPOSITION
NTAPI
RtlpExecuteHandlerForException(_Inout_ struct _EXCEPTION_RECORD *ExceptionRecord, _In_ PVOID EstablisherFrame, _Inout_ struct _CONTEXT *ContextRecord, _Inout_ PDISPATCHER_CONTEXT DispatcherContext, _In_ PEXCEPTION_ROUTINE ExceptionRoutine);

EXCEPTION_DISPOSITION
NTAPI
RtlpExecuteHandlerForUnwind(_Inout_ struct _EXCEPTION_RECORD *ExceptionRecord, _In_ PVOID EstablisherFrame, _Inout_ struct _CONTEXT *ContextRecord, _Inout_ PDISPATCHER_CONTEXT DispatcherContext, _In_ PEXCEPTION_ROUTINE ExceptionRoutine);

#endif

#ifdef _M_ARM64

/* arm64/except.c */

EXCEPTION_DISPOSITION
NTAPI
RtlpExceptionHandler(_In_ struct _EXCEPTION_RECORD *ExceptionRecord, _In_ PVOID EstablisherFrame, _Inout_ struct _CONTEXT *ContextRecord, _Inout_ PVOID DispatcherContext);

EXCEPTION_DISPOSITION
NTAPI
RtlpUnwindHandler(_In_ struct _EXCEPTION_RECORD *ExceptionRecord, _In_ PVOID EstablisherFrame, _Inout_ struct _CONTEXT *ContextRecord, _Inout_ PVOID DispatcherContext);

VOID
NTAPI
RtlpArm64RestoreCollidedFrame(_Inout_ PDISPATCHER_CONTEXT DispatcherContext, _Out_ struct _CONTEXT *UnwindContext, _Out_writes_bytes_(NonVolatileRegistersLength) PVOID NonVolatileRegisters, _In_ ULONG NonVolatileRegistersLength, _Out_ PULONG64 EstablisherFrame);

#endif

#ifndef RTLP_RAISE_CONTEXT_FLAGS
#define RTLP_RAISE_CONTEXT_FLAGS CONTEXT_FULL
#endif

VOID
NTAPI
RtlpCheckLogException(IN PEXCEPTION_RECORD ExceptionRecord,
                      IN PCONTEXT ContextRecord,
                      IN PVOID ContextData,
                      IN ULONG Size);

VOID
NTAPI
RtlpCaptureContext(OUT PCONTEXT ContextRecord);

//
// Debug Service calls
//
ULONG
NTAPI
DebugService(
    IN ULONG Service,
    IN PVOID Argument1,
    IN PVOID Argument2,
    IN PVOID Argument3,
    IN PVOID Argument4
);

VOID
NTAPI
DebugService2(
    IN PVOID Argument1,
    IN PVOID Argument2,
    IN ULONG Service
);

#endif /* !_BLDR_ */

/* bitset64.c */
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

/* Tags for the String Allocators */
#define TAG_USTR        'RTSU'
#define TAG_ASTR        'RTSA'
#define TAG_OSTR        'RTSO'

/* codepagetable.c */
VOID
NTAPI
RtlpSetNlsTables(
    _In_ PUSHORT AnsiTableBase,
    _In_ PUSHORT OemTableBase,
    _In_ PUSHORT CaseTableBase);

WCHAR
NTAPI
RtlpUpcaseUnicodeChar(IN WCHAR Source);

WCHAR
NTAPI
RtlpDowncaseUnicodeChar(IN WCHAR Source);

/* <arch>/: processor.c */
BOOLEAN
NTAPI
RtlpGetCurrentProcessorNumberFast(
    _Out_ PPROCESSOR_NUMBER ProcessorNumber);

BOOLEAN
NTAPI
RtlpIsProcessorFeaturePresentArch(
    _In_ ULONG ProcessorFeature,
    _Out_ PBOOLEAN Present);

#ifndef _BLDR_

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

/* imageresource.c */
#define RTLP_MAX_RESOURCE_LANGUAGES 20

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

/* Provided by the environment */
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

/* ReactOS only */
VOID
NTAPI
LdrpInitializeProcessCompat(PVOID pProcessActctx, PVOID* pOldShimData);

PVOID
NTAPI
RtlpDebugBufferCommit(_Inout_ PRTL_DEBUG_INFORMATION Buffer,
                      _In_ SIZE_T Size);

#endif /* !_BLDR_ */

/* EOF */
