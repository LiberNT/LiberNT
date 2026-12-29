/*
 * PROJECT:     LiberNT DDK
 * LICENSE:     GPL-3.0 (https://spdx.org/licenses/GPL-3.0)
 * PURPOSE:     LoongArch64 page and barrier definitions
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

$if (_WDMDDK_)
#define PASSIVE_LEVEL 0
#define LOW_LEVEL 0
#define APC_LEVEL 1
#define DISPATCH_LEVEL 2
#define CLOCK_LEVEL 13
#define IPI_LEVEL 14
#define DRS_LEVEL 14
#define POWER_LEVEL 14
#define PROFILE_LEVEL 15
#define HIGH_LEVEL 15
#define PAGE_SHIFT 12L
#define PAGE_SIZE 0x1000
#define KeMemoryBarrier() MemoryBarrier()

#define KI_USER_SHARED_DATA 0xFFFFF78000000000ULL
#define SharedUserData ((KUSER_SHARED_DATA * const)KI_USER_SHARED_DATA)

#ifndef KERNEL_STACK_SCALE
#define KERNEL_STACK_SCALE 1
#endif
#define KERNEL_STACK_SIZE (0x8000 * KERNEL_STACK_SCALE)
#define KERNEL_LARGE_STACK_SIZE (0x12000 * KERNEL_STACK_SCALE)
#define KERNEL_LARGE_STACK_COMMIT KERNEL_STACK_SIZE

#define EXCEPTION_READ_FAULT 0
#define EXCEPTION_WRITE_FAULT 1
#define EXCEPTION_EXECUTE_FAULT 8

extern NTKERNELAPI volatile KSYSTEM_TIME KeTickCount;

#ifndef __ASSEMBLER__
FORCEINLINE
ULONG64
ReadTimeStampCounter(VOID)
{
    ULONG64 Counter;

    __asm__ __volatile__("rdtime.d %0, $zero" : "=r"(Counter));
    return Counter;
}
#endif

#ifndef PreFetchCacheLine
#define PreFetchCacheLine(l, a) __builtin_prefetch((const void *)(a))
#endif
#ifndef PrefetchForWrite
#define PrefetchForWrite(p) __builtin_prefetch((const void *)(p), 1)
#endif
#ifndef ReadForWriteAccess
#define ReadForWriteAccess(p) (*(p))
#endif

NTKERNELAPI
KIRQL
NTAPI
KeGetCurrentIrql(VOID);

NTKERNELAPI
KIRQL
FASTCALL
KfRaiseIrql(_In_ KIRQL NewIrql);

NTKERNELAPI
VOID
FASTCALL
KfLowerIrql(_In_ KIRQL NewIrql);

#define KeRaiseIrql(Level, Previous) (*(Previous) = KfRaiseIrql(Level))
#define KeLowerIrql(Level) KfLowerIrql(Level)

#ifndef __ASSEMBLER__
typedef struct _KFLOATING_SAVE
{
    ULONG Fcsr;
    ULONG Reserved;
} KFLOATING_SAVE, *PKFLOATING_SAVE;
#endif

#define PAUSE_PROCESSOR YieldProcessor();

_IRQL_requires_max_(DISPATCH_LEVEL)
_IRQL_saves_
_IRQL_raises_(DISPATCH_LEVEL)
NTKERNELAPI
KIRQL
NTAPI
KeRaiseIrqlToDpcLevel(VOID);

NTKERNELAPI
KIRQL
NTAPI
KeRaiseIrqlToSynchLevel(VOID);

NTKERNELAPI
ULONG
NTAPI
KeGetCurrentProcessorNumber(VOID);

NTSYSAPI
PKTHREAD
NTAPI
KeGetCurrentThread(VOID);

_Always_(_Post_satisfies_(return<=0))
_Must_inspect_result_
_IRQL_requires_max_(DISPATCH_LEVEL)
FORCEINLINE
NTSTATUS
KeSaveFloatingPointState(
    _Out_ PKFLOATING_SAVE FloatSave)
{
    UNREFERENCED_PARAMETER(FloatSave);
    return STATUS_SUCCESS;
}

_Success_(1)
FORCEINLINE
NTSTATUS
KeRestoreFloatingPointState(
    _In_ PKFLOATING_SAVE FloatSave)
{
    UNREFERENCED_PARAMETER(FloatSave);
    return STATUS_SUCCESS;
}

FORCEINLINE
ULONG
KeGetCurrentProcessorIndex(VOID)
{
    extern NTKERNELAPI ULONG NTAPI KeGetCurrentProcessorNumberEx(
        _Out_opt_ PPROCESSOR_NUMBER ProcNumber);
    return KeGetCurrentProcessorNumberEx(NULL);
}

VOID
KeFlushIoBuffers(
    _In_ PMDL Mdl,
    _In_ BOOLEAN ReadOperation,
    _In_ BOOLEAN DmaOperation);

#if defined(_NTOSKRNL_) || defined(_NTHAL_) || defined(_NTSYSTEM_)
FORCEINLINE
VOID
_KeQueryTickCount(
    _Out_ PLARGE_INTEGER CurrentCount)
{
    CurrentCount->QuadPart = ReadNoFence64((const volatile LONG64 *)&KeTickCount);
}
#define KeQueryTickCount(CurrentCount) _KeQueryTickCount(CurrentCount)
#else
NTKERNELAPI VOID NTAPI KeQueryTickCount(_Out_ PLARGE_INTEGER CurrentCount);
#endif
$endif (_WDMDDK_)

$if (_WDMDDK_ || _WINNT_)
FORCEINLINE VOID YieldProcessor(VOID)
{
    __asm__ __volatile__("nop" ::: "memory");
}
#define DbgRaiseAssertionFailure() __debugbreak()
$endif (_WDMDDK_ || _WINNT_)
