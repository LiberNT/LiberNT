/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Kernel declarations the hypervisor engine uses, for a host build of its sources
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

/* No libc header that defines the fixed-width types: the engine defines them as Windows does */
#include <stddef.h>
#include <stdio.h>

/* Not <string.h>: it declares ffs, which the engine defines */
void *memset(void *Destination, int Value, size_t Size);
void *memcpy(void *Destination, const void *Source, size_t Size);

#define __LIBERNT__ 1
#define _In_
#define _In_opt_
#define _Inout_
#define _Out_
#define _Out_opt_
#define _In_reads_(x)
#define _Out_writes_(x)
#define _In_reads_bytes_(x)
#define _Out_writes_bytes_(x)
#define NTAPI
#define FASTCALL
#define FORCEINLINE static inline
#define DECLSPEC_ALIGN(x) __attribute__((aligned(x)))
#define DEFINE_ENUM_FLAG_OPERATORS(x)
#define C_ASSERT(e) _Static_assert(e, #e)
#define UNREFERENCED_PARAMETER(x) ((void)(x))
#define PAGED_CODE() ((void)0)
#define FIELD_OFFSET(t, f) ((long)offsetof(t, f))
#define CONTAINING_RECORD(a, t, f) ((t *)((char *)(a) - offsetof(t, f)))
#define ALL_PROCESSOR_GROUPS 0xFFFF
#define PAGE_SIZE 0x1000
#define PAGE_SHIFT 12
#define KE_MAXIMUM_PROCESSORS 64
#define DISPATCH_LEVEL 2
#define PASSIVE_LEVEL 0
#define APC_LEVEL 1
#define IO_NO_INCREMENT 0
#define TRUE 1
#define FALSE 0

void abort(void);
void exit(int);
void *calloc(size_t, size_t);
void free(void *);

extern unsigned long HostAssertFailures;
#define ASSERT(x) \
    do { if (!(x)) { HostAssertFailures++; fprintf(stderr, "ASSERT %s:%d %s\n", __FILE__, __LINE__, #x); } } while (0)
#define NT_ASSERT ASSERT

typedef void VOID, *PVOID;
typedef char CHAR, *PCHAR;
typedef unsigned char UCHAR, *PUCHAR, BOOLEAN, *PBOOLEAN, UINT8, BYTE, KIRQL, *PKIRQL;
typedef signed char INT8;
typedef short SHORT, INT16;
typedef unsigned short USHORT, UINT16, WCHAR;
typedef int LONG, *PLONG, INT32, INT, NTSTATUS, BOOL;
typedef unsigned int ULONG, *PULONG, UINT32, UINT, DWORD;
typedef long long LONGLONG, LONG64, *PLONG64, INT64;
typedef unsigned long long ULONGLONG, ULONG64, *PULONG64, UINT64, DWORD64;
typedef unsigned long long ULONG_PTR, SIZE_T, *PULONG_PTR, KAFFINITY;
typedef long long LONG_PTR;
typedef PVOID HANDLE;
typedef ULONG_PTR KSPIN_LOCK, *PKSPIN_LOCK;
typedef CHAR KPROCESSOR_MODE;
typedef int HRESULT;

#define ANYSIZE_ARRAY 1
typedef struct _LUID { ULONG LowPart; LONG HighPart; } LUID;

typedef union _LARGE_INTEGER
{
    struct
    {
        ULONG LowPart;
        LONG HighPart;
    };
    LONGLONG QuadPart;
} LARGE_INTEGER, *PLARGE_INTEGER, PHYSICAL_ADDRESS;

typedef struct _KEVENT
{
    volatile LONG Signaled;
} KEVENT, *PKEVENT;

typedef struct _PROCESSOR_NUMBER
{
    USHORT Group;
    UCHAR Number;
    UCHAR Reserved;
} PROCESSOR_NUMBER, *PPROCESSOR_NUMBER;

typedef struct _KPRCB
{
    ULONG Number;
} KPRCB, *PKPRCB;

typedef struct _EX_TIMER *PEX_TIMER;
typedef struct _EX_PUSH_LOCK
{
    volatile ULONG_PTR Value;
} EX_PUSH_LOCK, *PEX_PUSH_LOCK;

typedef enum _EVENT_TYPE { NotificationEvent, SynchronizationEvent } EVENT_TYPE;
typedef enum _KWAIT_REASON { Executive = 0, UserRequest = 6 } KWAIT_REASON;
#define KernelMode 0
#define UserMode 1

#define STATUS_SUCCESS ((NTSTATUS)0x00000000L)
#define STATUS_TIMEOUT ((NTSTATUS)0x00000102L)
#define STATUS_PENDING ((NTSTATUS)0x00000103L)
#define STATUS_INVALID_PARAMETER ((NTSTATUS)0xC000000DL)
#define STATUS_NOT_SUPPORTED ((NTSTATUS)0xC00000BBL)
#define STATUS_INSUFFICIENT_RESOURCES ((NTSTATUS)0xC000009AL)
#define STATUS_CANCELLED ((NTSTATUS)0xC0000120L)
#define STATUS_DEVICE_BUSY ((NTSTATUS)0x80000011L)
#define STATUS_INVALID_DEVICE_STATE ((NTSTATUS)0xC0000184L)
#define STATUS_HV_INVALID_VP_STATE ((NTSTATUS)0xC0350015L)
#define NT_SUCCESS(s) ((NTSTATUS)(s) >= 0)

/* Every interlocked routine is a point where the test may let another processor act */
void HostStep(void);
static inline LONG InterlockedOr(volatile LONG *p, LONG v) { HostStep(); return __atomic_fetch_or(p, v, __ATOMIC_SEQ_CST); }
static inline LONG InterlockedAnd(volatile LONG *p, LONG v) { HostStep(); return __atomic_fetch_and(p, v, __ATOMIC_SEQ_CST); }
static inline LONG InterlockedExchange(volatile LONG *p, LONG v) { LONG o; HostStep(); o = __atomic_exchange_n(p, v, __ATOMIC_SEQ_CST); HostStep(); return o; }
static inline LONG InterlockedExchangeAdd(volatile LONG *p, LONG v) { HostStep(); return __atomic_fetch_add(p, v, __ATOMIC_SEQ_CST); }
static inline LONG InterlockedIncrement(volatile LONG *p) { HostStep(); return __atomic_add_fetch(p, 1, __ATOMIC_SEQ_CST); }
static inline LONG InterlockedDecrement(volatile LONG *p) { HostStep(); return __atomic_sub_fetch(p, 1, __ATOMIC_SEQ_CST); }
static inline LONG InterlockedCompareExchange(volatile LONG *p, LONG n, LONG o) { HostStep(); __atomic_compare_exchange_n(p, &o, n, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST); return o; }
static inline LONG64 InterlockedOr64(volatile LONG64 *p, LONG64 v) { HostStep(); return __atomic_fetch_or(p, v, __ATOMIC_SEQ_CST); }
static inline LONG64 InterlockedAnd64(volatile LONG64 *p, LONG64 v) { HostStep(); return __atomic_fetch_and(p, v, __ATOMIC_SEQ_CST); }
static inline LONG64 InterlockedExchange64(volatile LONG64 *p, LONG64 v) { LONG64 o; HostStep(); o = __atomic_exchange_n(p, v, __ATOMIC_SEQ_CST); HostStep(); return o; }
static inline LONG64 InterlockedExchangeAdd64(volatile LONG64 *p, LONG64 v) { HostStep(); return __atomic_fetch_add(p, v, __ATOMIC_SEQ_CST); }
static inline LONG64 InterlockedCompareExchange64(volatile LONG64 *p, LONG64 n, LONG64 o) { HostStep(); __atomic_compare_exchange_n(p, &o, n, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST); return o; }
static inline PVOID InterlockedExchangePointer(PVOID volatile *p, PVOID v) { HostStep(); return __atomic_exchange_n(p, v, __ATOMIC_SEQ_CST); }
static inline PVOID InterlockedCompareExchangePointer(PVOID volatile *p, PVOID n, PVOID o) { HostStep(); __atomic_compare_exchange_n(p, &o, n, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST); return o; }
static inline LONG ReadAcquire(const volatile LONG *p) { return __atomic_load_n(p, __ATOMIC_ACQUIRE); }
static inline LONG ReadNoFence(const volatile LONG *p) { return __atomic_load_n(p, __ATOMIC_RELAXED); }
static inline LONG64 ReadAcquire64(const volatile LONG64 *p) { return __atomic_load_n(p, __ATOMIC_ACQUIRE); }
static inline LONG64 ReadNoFence64(const volatile LONG64 *p) { return __atomic_load_n(p, __ATOMIC_RELAXED); }
static inline PVOID ReadPointerAcquire(PVOID const volatile *p) { return __atomic_load_n(p, __ATOMIC_ACQUIRE); }
static inline void WriteRelease(volatile LONG *p, LONG v) { __atomic_store_n(p, v, __ATOMIC_RELEASE); }
static inline void WriteNoFence(volatile LONG *p, LONG v) { __atomic_store_n(p, v, __ATOMIC_RELAXED); }
static inline void WriteRelease64(volatile LONG64 *p, LONG64 v) { __atomic_store_n(p, v, __ATOMIC_RELEASE); }
static inline void WriteNoFence64(volatile LONG64 *p, LONG64 v) { __atomic_store_n(p, v, __ATOMIC_RELAXED); }
static inline void KeMemoryBarrier(void) { __atomic_thread_fence(__ATOMIC_SEQ_CST); }
static inline void YieldProcessor(void) { HostStep(); }

/* Processor state the test supplies */
ULONG64 HostRdtsc(void);
#define __rdtsc HostRdtsc
ULONG64 __readmsr(ULONG Msr);
void __writemsr(ULONG Msr, ULONG64 Value);
ULONG64 __readcr0(void);
ULONG64 __readcr2(void);
ULONG64 __readcr3(void);
ULONG64 __readcr4(void);
void __writecr0(ULONG64 Value);
void __writecr2(ULONG64 Value);
void __writecr4(ULONG64 Value);
ULONG64 __readdr(ULONG Register);
void __writedr(ULONG Register, ULONG64 Value);
ULONG64 __readeflags(void);
void __writeeflags(ULONG64 Value);
void __wbinvd(void);
void __cpuid(int Registers[4], int Function);
void __cpuidex(int Registers[4], int Function, int SubFunction);

void KeInitializeSpinLock(PKSPIN_LOCK Lock);
void KeAcquireSpinLock(PKSPIN_LOCK Lock, PKIRQL OldIrql);
void KeReleaseSpinLock(PKSPIN_LOCK Lock, KIRQL NewIrql);
void KeRaiseIrql(KIRQL NewIrql, PKIRQL OldIrql);
void KeLowerIrql(KIRQL NewIrql);
KIRQL KeGetCurrentIrql(void);
PKPRCB KeGetCurrentPrcb(void);
ULONG KeGetCurrentProcessorNumberEx(PPROCESSOR_NUMBER ProcNumber);
ULONG KeQueryMaximumProcessorCountEx(USHORT GroupNumber);
PHYSICAL_ADDRESS MmGetPhysicalAddress(PVOID BaseAddress);
void KeInitializeEvent(PKEVENT Event, EVENT_TYPE Type, BOOLEAN State);
LONG KeSetEvent(PKEVENT Event, LONG Increment, BOOLEAN Wait);
void KeClearEvent(PKEVENT Event);
NTSTATUS KeWaitForSingleObject(PVOID Object, KWAIT_REASON WaitReason, KPROCESSOR_MODE WaitMode, BOOLEAN Alertable,
                               PLARGE_INTEGER Timeout);
BOOLEAN KeShouldYieldProcessor(void);
BOOLEAN PsIsThreadTerminating(PVOID Thread);
PVOID PsGetCurrentThread(void);
void KeEnterCriticalRegion(void);
void KeLeaveCriticalRegion(void);
BOOLEAN KeAreApcsDisabled(void);
void ExAcquirePushLockExclusive(PEX_PUSH_LOCK Lock);
void ExReleasePushLockExclusive(PEX_PUSH_LOCK Lock);
void ExAcquirePushLockShared(PEX_PUSH_LOCK Lock);
void ExReleasePushLockShared(PEX_PUSH_LOCK Lock);
void ExInitializePushLock(PEX_PUSH_LOCK Lock);
ULONG DbgPrint(const char *Format, ...);
void RtlRaiseStatus(NTSTATUS Status);

#define DECLSPEC_NORETURN __attribute__((noreturn))
typedef ULONG_PTR PFN_NUMBER, *PPFN_NUMBER;
typedef const WCHAR *PCWSTR;
typedef struct _LIST_ENTRY { struct _LIST_ENTRY *Flink, *Blink; } LIST_ENTRY, *PLIST_ENTRY;
typedef struct _MDL { struct _MDL *Next; SHORT Size; SHORT MdlFlags; PVOID StartVa; ULONG ByteCount; ULONG ByteOffset; } MDL, *PMDL;
typedef struct _EPROCESS *PEPROCESS;
typedef struct _ETHREAD *PETHREAD;
typedef volatile LONG EX_SPIN_LOCK, *PEX_SPIN_LOCK;
typedef struct _IOMMU_DMA_DOMAIN *PIOMMU_DMA_DOMAIN;
typedef struct _DMA_IOMMU_INTERFACE_EX { USHORT Size; USHORT Version; PVOID Routines[24]; } DMA_IOMMU_INTERFACE_EX;
typedef VOID EXT_CALLBACK(PEX_TIMER Timer, PVOID Context);
typedef EXT_CALLBACK *PEXT_CALLBACK;

typedef struct _KPCR
{
    PVOID GdtBase;
    PVOID TssBase;
} KPCR, *PKPCR;
PKPCR KeGetPcr(void);

typedef struct _M128A { ULONG64 Low; LONG64 High; } M128A;
typedef struct _XSAVE_FORMAT
{
    USHORT ControlWord;
    USHORT StatusWord;
    UCHAR TagWord;
    UCHAR Reserved1;
    USHORT ErrorOpcode;
    ULONG ErrorOffset;
    USHORT ErrorSelector;
    USHORT Reserved2;
    ULONG DataOffset;
    USHORT DataSelector;
    USHORT Reserved3;
    ULONG MxCsr;
    ULONG MxCsr_Mask;
    M128A FloatRegisters[8];
    M128A XmmRegisters[16];
    UCHAR Reserved4[96];
} XSAVE_FORMAT, *PXSAVE_FORMAT;
typedef struct _XSAVE_AREA_HEADER { ULONG64 Mask; ULONG64 CompactionMask; ULONG64 Reserved2[6]; } XSAVE_AREA_HEADER;
typedef struct _XSAVE_AREA { XSAVE_FORMAT LegacyState; XSAVE_AREA_HEADER Header; } XSAVE_AREA, *PXSAVE_AREA;
void _xsave64(PVOID Area, ULONG64 Mask);
void _xrstor64(const void *Area, ULONG64 Mask);
void _fxsave64(PVOID Area);
void _fxrstor64(const void *Area);

typedef unsigned long long uintptr_t;
typedef long long intptr_t;
#define MAXLONG64 0x7FFFFFFFFFFFFFFFLL
#define RTL_NUMBER_OF(a) (sizeof(a) / sizeof((a)[0]))
#define RtlZeroMemory(d, l) memset((d), 0, (l))
#define RtlCopyMemory(d, s, l) memcpy((d), (s), (l))
#define BYTE_OFFSET(v) ((ULONG)((ULONG_PTR)(v) & (PAGE_SIZE - 1)))
#ifndef min
#define min(a, b) (((a) < (b)) ? (a) : (b))
#endif
#ifndef max
#define max(a, b) (((a) > (b)) ? (a) : (b))
#endif
static inline BOOLEAN BitScanForward(PULONG Index, ULONG Mask) { if (!Mask) return FALSE; *Index = (ULONG)__builtin_ctz(Mask); return TRUE; }
static inline ULONG64 __umulh(ULONG64 a, ULONG64 b) { return (ULONG64)(((unsigned __int128)a * b) >> 64); }
void _xsetbv(unsigned int Register, unsigned long Value);
unsigned long _xgetbv(unsigned int Register);
DECLSPEC_NORETURN void ExRaiseStatus(NTSTATUS Status);

#define _SEH2_TRY {
#define _SEH2_EXCEPT(x) } if (0) {
#define _SEH2_END }
#define _SEH2_GetExceptionCode() ((NTSTATUS)0)
#define _SEH2_YIELD(x) x
#define EXCEPTION_EXECUTE_HANDLER 1

#define STATUS_UNSUCCESSFUL ((NTSTATUS)0xC0000001L)
#define STATUS_ACCESS_DENIED ((NTSTATUS)0xC0000022L)
#define STATUS_NOT_FOUND ((NTSTATUS)0xC0000225L)
#define STATUS_HV_FEATURE_UNAVAILABLE ((NTSTATUS)0xC035001EL)
#define STATUS_INVALID_DEVICE_REQUEST ((NTSTATUS)0xC0000010L)
#define STATUS_OBJECT_NAME_COLLISION ((NTSTATUS)0xC0000035L)
#define STATUS_ALERTED ((NTSTATUS)0x00000101L)
#define STATUS_USER_APC ((NTSTATUS)0x000000C0L)

#define CR0_PE 0x00000001
#define CR0_MP 0x00000002
#define CR0_EM 0x00000004
#define CR0_TS 0x00000008
#define CR0_ET 0x00000010
#define CR0_NE 0x00000020
#define CR0_WP 0x00010000
#define CR0_AM 0x00040000
#define CR0_NW 0x20000000
#define CR0_CD 0x40000000
#define CR0_PG 0x80000000

typedef struct _KAPC_STATE { BOOLEAN KernelApcPending; BOOLEAN UserApcPending; } KAPC_STATE;
typedef struct _KTHREAD { KAPC_STATE ApcState; } KTHREAD, *PKTHREAD;
PKTHREAD KeGetCurrentThread(void);

#define EX_TIMER_HIGH_RESOLUTION 0x4
#define EX_TIMER_NO_WAKE 0x8
typedef struct _EXT_SET_PARAMETERS { ULONG Version; ULONG Reserved; LONGLONG NoWakeTolerance; } EXT_SET_PARAMETERS, *PEXT_SET_PARAMETERS;
typedef struct _EXT_DELETE_PARAMETERS { ULONG Version; ULONG Reserved; PVOID DeleteCallback; PVOID DeleteContext; } EXT_DELETE_PARAMETERS, *PEXT_DELETE_PARAMETERS;
PEX_TIMER ExAllocateTimer(PEXT_CALLBACK Callback, PVOID CallbackContext, ULONG Attributes);
BOOLEAN ExSetTimer(PEX_TIMER Timer, LONGLONG DueTime, LONGLONG Period, PEXT_SET_PARAMETERS Parameters);
BOOLEAN ExCancelTimer(PEX_TIMER Timer, PVOID Parameters);
BOOLEAN ExDeleteTimer(PEX_TIMER Timer, BOOLEAN Cancel, BOOLEAN Wait, PEXT_DELETE_PARAMETERS Parameters);
static inline void ExInitializeSetTimerParameters(PEXT_SET_PARAMETERS p) { memset(p, 0, sizeof(*p)); }
static inline void ExInitializeDeleteTimerParameters(PEXT_DELETE_PARAMETERS p) { memset(p, 0, sizeof(*p)); }
