/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later
 * PURPOSE:     Native Alpha OSF kernel declarations
 */
#include <reactos/alpha/address.h>
#define KI_USER_SHARED_DATA ALPHA_SHARED_DATA_VA
#define SharedUserData ((KUSER_SHARED_DATA * const)KI_USER_SHARED_DATA)
#define PASSIVE_LEVEL 0
#define LOW_LEVEL 0
#define APC_LEVEL 1
#define DISPATCH_LEVEL 2
#define CLOCK_LEVEL 13
#define IPI_LEVEL 14
#define POWER_LEVEL 14
#define PROFILE_LEVEL 15
#define HIGH_LEVEL 15
#define PAGE_SIZE 8192
#define PAGE_SHIFT 13
#define KERNEL_STACK_SIZE 16384
#define KERNEL_LARGE_STACK_SIZE 32768
#define KERNEL_LARGE_STACK_COMMIT KERNEL_STACK_SIZE
#define EXCEPTION_READ_FAULT 0
#define EXCEPTION_WRITE_FAULT 1
#define EXCEPTION_EXECUTE_FAULT 8
#define YieldProcessor() __asm__ __volatile__("nop" ::: "memory")
#define PAUSE_PROCESSOR YieldProcessor()
#define DbgRaiseAssertionFailure __alpha_raise_assertion_failure
#define KeMemoryBarrier() __atomic_thread_fence(__ATOMIC_SEQ_CST)
#define KeFlushIoBuffers(_Mdl, _ReadOperation, _DmaOperation) __asm__ __volatile__("mb" ::: "memory")
NTKERNELAPI VOID NTAPI KeQueryTickCount(_Out_ PLARGE_INTEGER CurrentCount);
NTKERNELAPI PKTHREAD NTAPI KeGetCurrentThread(VOID);
NTKERNELAPI ULONG NTAPI KeGetCurrentProcessorNumber(VOID);
#ifndef _ALPHA_KE_GET_CUR_PROC_IDX_DEFINED
#define _ALPHA_KE_GET_CUR_PROC_IDX_DEFINED
FORCEINLINE ULONG KeGetCurrentProcessorIndex(VOID) { return KeGetCurrentProcessorNumber(); }
#endif
NTKERNELAPI KIRQL NTAPI KeGetCurrentIrql(VOID);
NTKERNELAPI VOID NTAPI KeRaiseIrql(KIRQL NewIrql, PKIRQL OldIrql);
NTKERNELAPI KIRQL NTAPI KfRaiseIrql(KIRQL NewIrql);
NTKERNELAPI VOID NTAPI KfLowerIrql(KIRQL NewIrql);
#define KeLowerIrql(NewIrql) KfLowerIrql(NewIrql)
NTKERNELAPI KIRQL NTAPI KeRaiseIrqlToDpcLevel(VOID);
NTKERNELAPI KIRQL NTAPI KeRaiseIrqlToSynchLevel(VOID);
#if !defined(__ASSEMBLER__) && !defined(_ALPHA_KFLOATING_SAVE_DEFINED)
#define _ALPHA_KFLOATING_SAVE_DEFINED
typedef struct _KFLOATING_SAVE
{
    ULONG Dummy;
} KFLOATING_SAVE, *PKFLOATING_SAVE;
FORCEINLINE NTSTATUS KeSaveFloatingPointState(_Out_ PKFLOATING_SAVE FloatSave)
{
    UNREFERENCED_PARAMETER(FloatSave);
    return STATUS_SUCCESS;
}
FORCEINLINE NTSTATUS KeRestoreFloatingPointState(_In_ PKFLOATING_SAVE FloatSave)
{
    UNREFERENCED_PARAMETER(FloatSave);
    return STATUS_SUCCESS;
}
#endif
