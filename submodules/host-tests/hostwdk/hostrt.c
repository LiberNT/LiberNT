/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Weak default kernel routines for host tests; a test, or the source it includes, replaces any of them
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntifs.h>
#include <hostrt.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <signal.h>
#include <pseh/pseh2.h>
#include <wchar.h>
#include <strings.h>
#include <errno.h>

#ifndef MAXSIZE_T
#define MAXSIZE_T ((SIZE_T)~((SIZE_T)0))
#endif

static WCHAR HostUpcase(WCHAR c);
static WCHAR HostDowncase(WCHAR c);

#define WEAK __attribute__((weak))

/* macOS reports every protection fault as BUS_ADRALN */
#ifdef __APPLE__
#define HOST_SIGNAL_IS_MISALIGNMENT(Signal, Info) FALSE
#else
#define HOST_SIGNAL_IS_MISALIGNMENT(Signal, Info) ((Signal) == SIGBUS && (Info)->si_code == BUS_ADRALN)
#endif

volatile CCHAR KeNumberProcessors WEAK = 1;
ULONG NtGlobalFlag WEAK;
BOOLEAN SmpDbgEnabled WEAK;
KPROCESSOR_MODE HostPreviousMode WEAK = KernelMode;
PEPROCESS PsInitialSystemProcess WEAK;
ULONG HostWaitCalls, HostDelayCalls;

/* The processor block of the calling host thread, as the architecture lays it out, and the thread it names */
/* It starts on a page, as the kernel allocates it: the ARMv7 one shares its register with other bits */
#define HOST_PCR_SIZE 0x10000
static _Thread_local UCHAR HostPcrPages[HOST_PCR_SIZE + PAGE_SIZE];
#define HostPcr ((PUCHAR)(((ULONG_PTR)HostPcrPages + PAGE_SIZE - 1) & ~(ULONG_PTR)(PAGE_SIZE - 1)))
static _Thread_local ULONG64 HostThreadObject[0x400];
static _Thread_local BOOLEAN HostPcrReady;
static _Thread_local PUCHAR HostBoundPcr;

/* A test playing several processors binds each thread to a processor control region it built */
VOID HostUseProcessorBlock(PVOID Pcr) { HostBoundPcr = Pcr; }

PUCHAR HostProcessorBlock(ULONG Offset)
{
    if (HostBoundPcr)
        return HostBoundPcr + Offset;
    if (!HostPcrReady)
    {
        HostPcrReady = TRUE;
        HostArchInitializeProcessorBlock(HostPcr, HostThreadObject);
    }
    if (Offset >= HOST_PCR_SIZE)
        HostFail("offset %#x is outside the host processor block", Offset);
    return HostPcr + Offset;
}

/* The shared user data page is where the headers say, for kernel and user code alike */
#ifndef HOST_SHARED_USER_PAGE
__attribute__((constructor)) static VOID HostMapSharedUserData(VOID)
{
    if (mmap((PVOID)0x7FFE0000, 0x1000, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) != (PVOID)0x7FFE0000)
    {
        perror("hostrt: shared user data page");
        abort();
    }
}
#else
/* The host reserves that address: the mirrored headers name this page instead */
__attribute__((aligned(0x1000))) UCHAR HostSharedUserPage[0x1000];
#endif
VOID HostSetInterruptTime(ULONG64 Time)
{
    SharedUserData->InterruptTime.High2Time = (LONG)(Time >> 32);
    SharedUserData->InterruptTime.LowPart = (ULONG)Time;
    SharedUserData->InterruptTime.High1Time = (LONG)(Time >> 32);
}
ULONG64 HostGetInterruptTime(VOID) { return KeQueryInterruptTime(); }
VOID HostSetSystemTime(ULONG64 Time)
{
    SharedUserData->SystemTime.High2Time = (LONG)(Time >> 32);
    SharedUserData->SystemTime.LowPart = (ULONG)Time;
    SharedUserData->SystemTime.High1Time = (LONG)(Time >> 32);
}

WEAK __attribute__((noreturn)) VOID HostFail(PCSTR Format, ...)
{
    va_list Arguments;
    fflush(stdout);
    fprintf(stderr, "FAIL: ");
    va_start(Arguments, Format);
    vfprintf(stderr, Format, Arguments);
    va_end(Arguments);
    fprintf(stderr, "\n");
    fflush(stderr);
    abort();
}

WEAK VOID __debugbreak(VOID) { HostFail("breakpoint"); }
WEAK VOID __fastfail(ULONG Code) { HostFail("fast fail %#x", Code); }
WEAK VOID __nop(VOID) { }
/* Interlocked operations */
WEAK LONG _InterlockedIncrement(LONG volatile *a) { return __atomic_add_fetch(a, 1, __ATOMIC_SEQ_CST); }
WEAK LONG _InterlockedDecrement(LONG volatile *a) { return __atomic_sub_fetch(a, 1, __ATOMIC_SEQ_CST); }
WEAK LONG _InterlockedExchange(LONG volatile *t, LONG v) { return __atomic_exchange_n(t, v, __ATOMIC_SEQ_CST); }
WEAK LONG _InterlockedExchangeAdd(LONG volatile *a, LONG v) { return __atomic_fetch_add(a, v, __ATOMIC_SEQ_CST); }
WEAK LONG _InterlockedCompareExchange(LONG volatile *d, LONG e, LONG c) { __atomic_compare_exchange_n(d, &c, e, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST); return c; }
WEAK LONG _InterlockedOr(LONG volatile *d, LONG v) { return __atomic_fetch_or(d, v, __ATOMIC_SEQ_CST); }
WEAK LONG _InterlockedAnd(LONG volatile *d, LONG v) { return __atomic_fetch_and(d, v, __ATOMIC_SEQ_CST); }
WEAK LONG _InterlockedXor(LONG volatile *d, LONG v) { return __atomic_fetch_xor(d, v, __ATOMIC_SEQ_CST); }
WEAK SHORT _InterlockedIncrement16(SHORT volatile *a) { return __atomic_add_fetch(a, 1, __ATOMIC_SEQ_CST); }
WEAK SHORT _InterlockedDecrement16(SHORT volatile *a) { return __atomic_sub_fetch(a, 1, __ATOMIC_SEQ_CST); }
WEAK SHORT _InterlockedCompareExchange16(SHORT volatile *d, SHORT e, SHORT c) { __atomic_compare_exchange_n(d, &c, e, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST); return c; }
WEAK SHORT _InterlockedOr16(SHORT volatile *d, SHORT v) { return __atomic_fetch_or(d, v, __ATOMIC_SEQ_CST); }
WEAK SHORT _InterlockedAnd16(SHORT volatile *d, SHORT v) { return __atomic_fetch_and(d, v, __ATOMIC_SEQ_CST); }
WEAK CHAR _InterlockedExchange8(CHAR volatile *t, CHAR v) { return __atomic_exchange_n(t, v, __ATOMIC_SEQ_CST); }
WEAK CHAR _InterlockedOr8(CHAR volatile *d, CHAR v) { return __atomic_fetch_or(d, v, __ATOMIC_SEQ_CST); }
WEAK CHAR _InterlockedAnd8(CHAR volatile *d, CHAR v) { return __atomic_fetch_and(d, v, __ATOMIC_SEQ_CST); }
WEAK LONG64 _InterlockedIncrement64(LONG64 volatile *a) { return __atomic_add_fetch(a, 1, __ATOMIC_SEQ_CST); }
WEAK LONG64 _InterlockedDecrement64(LONG64 volatile *a) { return __atomic_sub_fetch(a, 1, __ATOMIC_SEQ_CST); }
WEAK LONG64 _InterlockedExchange64(LONG64 volatile *t, LONG64 v) { return __atomic_exchange_n(t, v, __ATOMIC_SEQ_CST); }
WEAK LONG64 _InterlockedExchangeAdd64(LONG64 volatile *a, LONG64 v) { return __atomic_fetch_add(a, v, __ATOMIC_SEQ_CST); }
WEAK LONG64 _InterlockedCompareExchange64(LONG64 volatile *d, LONG64 e, LONG64 c) { __atomic_compare_exchange_n(d, &c, e, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST); return c; }
WEAK LONG64 _InterlockedOr64(LONG64 volatile *d, LONG64 v) { return __atomic_fetch_or(d, v, __ATOMIC_SEQ_CST); }
WEAK LONG64 _InterlockedAnd64(LONG64 volatile *d, LONG64 v) { return __atomic_fetch_and(d, v, __ATOMIC_SEQ_CST); }
WEAK LONG64 _InterlockedXor64(LONG64 volatile *d, LONG64 v) { return __atomic_fetch_xor(d, v, __ATOMIC_SEQ_CST); }
WEAK PVOID _InterlockedExchangePointer(PVOID volatile *t, PVOID v) { return __atomic_exchange_n(t, v, __ATOMIC_SEQ_CST); }
WEAK PVOID _InterlockedCompareExchangePointer(PVOID volatile *d, PVOID e, PVOID c) { __atomic_compare_exchange_n(d, &c, e, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST); return c; }
WEAK UCHAR _interlockedbittestandset(LONG volatile *b, LONG n) { return (BOOLEAN)((__atomic_fetch_or(&b[n >> 5], (LONG)(1U << (n & 31)), __ATOMIC_SEQ_CST) >> (n & 31)) & 1); }
WEAK UCHAR _interlockedbittestandreset(LONG volatile *b, LONG n) { return (BOOLEAN)((__atomic_fetch_and(&b[n >> 5], (LONG)~(1U << (n & 31)), __ATOMIC_SEQ_CST) >> (n & 31)) & 1); }
WEAK UCHAR _interlockedbittestandset64(LONG64 volatile *b, LONG64 n) { return (BOOLEAN)((__atomic_fetch_or(&b[n >> 6], (LONG64)(1ULL << (n & 63)), __ATOMIC_SEQ_CST) >> (n & 63)) & 1); }
WEAK UCHAR _interlockedbittestandreset64(LONG64 volatile *b, LONG64 n) { return (BOOLEAN)((__atomic_fetch_and(&b[n >> 6], (LONG64)~(1ULL << (n & 63)), __ATOMIC_SEQ_CST) >> (n & 63)) & 1); }
WEAK SHORT _InterlockedExchange16(SHORT volatile *t, SHORT v) { return __atomic_exchange_n(t, v, __ATOMIC_SEQ_CST); }
WEAK SHORT _InterlockedXor16(SHORT volatile *d, SHORT v) { return __atomic_fetch_xor(d, v, __ATOMIC_SEQ_CST); }
WEAK CHAR _InterlockedExchangeAdd8(CHAR volatile *a, CHAR v) { return __atomic_fetch_add(a, v, __ATOMIC_SEQ_CST); }
WEAK CHAR _InterlockedCompareExchange8(CHAR volatile *d, CHAR e, CHAR c) { __atomic_compare_exchange_n(d, &c, e, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST); return c; }
WEAK CHAR _InterlockedXor8(CHAR volatile *d, CHAR v) { return __atomic_fetch_xor(d, v, __ATOMIC_SEQ_CST); }
WEAK UCHAR _InterlockedCompareExchange128(LONG64 volatile *d, LONG64 h, LONG64 l, LONG64 *c)
{
    unsigned __int128 Expected = ((unsigned __int128)(ULONG64)c[1] << 64) | (ULONG64)c[0];
    unsigned __int128 Desired = ((unsigned __int128)(ULONG64)h << 64) | (ULONG64)l;
    BOOLEAN Done = __atomic_compare_exchange_n((unsigned __int128 volatile *)d, &Expected, Desired, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
    c[0] = (LONG64)(ULONG64)Expected;
    c[1] = (LONG64)(ULONG64)(Expected >> 64);
    return Done;
}
WEAK UCHAR _interlockedbittestandcomplement(LONG volatile *b, LONG n) { return (UCHAR)((__atomic_fetch_xor(&b[n >> 5], (LONG)(1U << (n & 31)), __ATOMIC_SEQ_CST) >> (n & 31)) & 1); }
WEAK UCHAR _interlockedbittestandcomplement64(LONG64 volatile *b, LONG64 n) { return (UCHAR)((__atomic_fetch_xor(&b[n >> 6], (LONG64)(1ULL << (n & 63)), __ATOMIC_SEQ_CST) >> (n & 63)) & 1); }
WEAK VOID _InterlockedAddLargeStatistic(LONG64 volatile *a, LONG v) { __atomic_fetch_add(a, v, __ATOMIC_SEQ_CST); }
WEAK UCHAR _BitScanForward(ULONG *Index, ULONG Mask) { if (!Mask) return 0; *Index = (ULONG)__builtin_ctz(Mask); return 1; }
WEAK UCHAR _BitScanReverse(ULONG *Index, ULONG Mask) { if (!Mask) return 0; *Index = 31 - (ULONG)__builtin_clz(Mask); return 1; }
WEAK UCHAR _BitScanForward64(ULONG *Index, ULONG64 Mask) { if (!Mask) return 0; *Index = (ULONG)__builtin_ctzll(Mask); return 1; }
WEAK UCHAR _BitScanReverse64(ULONG *Index, ULONG64 Mask) { if (!Mask) return 0; *Index = 63 - (ULONG)__builtin_clzll(Mask); return 1; }
WEAK UCHAR _bittest(LONG const *Base, LONG Bit) { return (UCHAR)((Base[Bit >> 5] >> (Bit & 31)) & 1); }
WEAK UCHAR _bittestandset(LONG *Base, LONG Bit) { UCHAR Old = _bittest(Base, Bit); Base[Bit >> 5] |= (LONG)(1U << (Bit & 31)); return Old; }
WEAK UCHAR _bittestandreset(LONG *Base, LONG Bit) { UCHAR Old = _bittest(Base, Bit); Base[Bit >> 5] &= (LONG)~(1U << (Bit & 31)); return Old; }
WEAK UCHAR _bittestandcomplement(LONG *Base, LONG Bit) { UCHAR Old = _bittest(Base, Bit); Base[Bit >> 5] ^= (LONG)(1U << (Bit & 31)); return Old; }
WEAK UCHAR _bittest64(LONG64 const *Base, LONG64 Bit) { return (UCHAR)((Base[Bit >> 6] >> (Bit & 63)) & 1); }
WEAK UCHAR _bittestandset64(LONG64 *Base, LONG64 Bit) { UCHAR Old = _bittest64(Base, Bit); Base[Bit >> 6] |= (LONG64)(1ULL << (Bit & 63)); return Old; }
WEAK UCHAR _bittestandreset64(LONG64 *Base, LONG64 Bit) { UCHAR Old = _bittest64(Base, Bit); Base[Bit >> 6] &= (LONG64)~(1ULL << (Bit & 63)); return Old; }
WEAK UCHAR _bittestandcomplement64(LONG64 *Base, LONG64 Bit) { UCHAR Old = _bittest64(Base, Bit); Base[Bit >> 6] ^= (LONG64)(1ULL << (Bit & 63)); return Old; }
WEAK ULONG64 _byteswap_uint64(ULONG64 Value) { return __builtin_bswap64(Value); }

/* Debug output and checks */
WEAK ULONG vDbgPrintEx(ULONG ComponentId, ULONG Level, PCSTR Format, va_list ap)
{
    (void)ComponentId;
    (void)Level;
    if (getenv("HOSTWDK_TRACE"))
        vfprintf(stderr, Format, ap);
    return 0;
}
WEAK ULONG DbgPrint(PCSTR Format, ...) { va_list ap; va_start(ap, Format); vDbgPrintEx(0, 0, Format, ap); va_end(ap); return 0; }
WEAK ULONG DbgPrintEx(ULONG ComponentId, ULONG Level, PCSTR Format, ...) { va_list ap; va_start(ap, Format); vDbgPrintEx(ComponentId, Level, Format, ap); va_end(ap); return 0; }
WEAK NTSTATUS DbgQueryDebugFilterState(ULONG ComponentId, ULONG Level) { (void)ComponentId; (void)Level; return FALSE; }
WEAK VOID RtlAssert(PVOID FailedAssertion, PVOID FileName, ULONG LineNumber, PCHAR Message)
{
    HostFail("ASSERT(%s) at %s:%u%s%s", (PCSTR)FailedAssertion, (PCSTR)FileName, LineNumber, Message ? " " : "", Message ? Message : "");
}
WEAK VOID KeBugCheckEx(ULONG Code, ULONG_PTR P1, ULONG_PTR P2, ULONG_PTR P3, ULONG_PTR P4)
{
    HostFail("bug check %#x (%#lx, %#lx, %#lx, %#lx)", Code, (unsigned long)P1, (unsigned long)P2, (unsigned long)P3, (unsigned long)P4);
    abort();
}
WEAK VOID KeBugCheck(ULONG Code) { KeBugCheckEx(Code, 0, 0, 0, 0); abort(); }
WEAK VOID ExRaiseStatus(NTSTATUS Status) { HostSehRaise(Status, __builtin_return_address(0)); }
#ifndef _M_AMD64
WEAK VOID NTAPI RtlFillMemoryUlong(PVOID Destination, SIZE_T Length, ULONG Pattern)
{
    for (SIZE_T i = 0; i < Length / sizeof(ULONG); i++)
        ((PULONG)Destination)[i] = Pattern;
}
#endif
WEAK VOID NTAPI RtlRaiseStatus(NTSTATUS Status) { HostSehRaise(Status, __builtin_return_address(0)); }

/* Guarded blocks: a per-thread chain of the frames pseh2.h pushes, innermost first */
static __thread HOST_SEH_FRAME *HostSehTop;
static __thread EXCEPTION_RECORD HostSehRecord;
static __thread CONTEXT HostSehContext;
static __thread EXCEPTION_POINTERS HostSehPointers;
BOOLEAN (*HostFaultHook)(PVOID Address);

void HostSehPush(HOST_SEH_FRAME *Frame)
{
    Frame->Previous = HostSehTop;
    Frame->Code = 0;
    Frame->Address = NULL;
    HostSehTop = Frame;
}

void HostSehPop(HOST_SEH_FRAME *Frame)
{
    if (HostSehTop != Frame)
        HostFail("guarded block %p left out of order, innermost is %p", (PVOID)Frame, (PVOID)HostSehTop);
    HostSehTop = Frame->Previous;
}

void HostSehUnwind(void *StackFrame)
{
    while (HostSehTop && (char *)HostSehTop < (char *)StackFrame)
        HostSehTop = HostSehTop->Previous;
}

void HostSehRaise(int Code, void *Address)
{
    HOST_SEH_FRAME *Frame = HostSehTop;

    if (!Frame)
        HostFail("unhandled exception %#x at %p", (ULONG)Code, Address);
    HostSehTop = Frame->Previous;
    Frame->Code = Code;
    Frame->Address = Address;
    siglongjmp(Frame->Jump, 1);
}

int HostSehFilter(HOST_SEH_FRAME *Frame, int Disposition)
{
    if (Disposition < 0)
        HostFail("EXCEPTION_CONTINUE_EXECUTION for exception %#x is not supported on the host", (ULONG)Frame->Code);
    if (Disposition == 0)
        HostSehRaise(Frame->Code, Frame->Address);
    return 1;
}

void *HostSehInformation(HOST_SEH_FRAME *Frame)
{
    RtlZeroMemory(&HostSehRecord, sizeof(HostSehRecord));
    HostSehRecord.ExceptionCode = Frame->Code;
    HostSehRecord.ExceptionAddress = Frame->Address;
    HostSehPointers.ExceptionRecord = &HostSehRecord;
    HostSehPointers.ContextRecord = &HostSehContext;
    return &HostSehPointers;
}

/* A fault outside every guarded block goes back to the default action and faults again */
static void HostSehSignal(int Signal, siginfo_t *Info, void *Context)
{
    (void)Context;
    if (HostFaultHook && HostFaultHook(Info->si_addr))
        return;
    if (!HostSehTop)
    {
        signal(Signal, SIG_DFL);
        return;
    }
    HostSehRaise(HOST_SIGNAL_IS_MISALIGNMENT(Signal, Info) ? STATUS_DATATYPE_MISALIGNMENT : STATUS_ACCESS_VIOLATION, Info->si_addr);
}

__attribute__((constructor)) static VOID HostSehInstall(VOID)
{
    struct sigaction Action = { 0 };

    Action.sa_sigaction = HostSehSignal;
    Action.sa_flags = SA_SIGINFO | SA_NODEFER;
    sigemptyset(&Action.sa_mask);
    sigaction(SIGSEGV, &Action, NULL);
    sigaction(SIGBUS, &Action, NULL);
}

/* Every host address is a user address, the stack included: the user range ends where the host's 47-bit one does */
WEAK PVOID MmHighestUserAddress = (PVOID)(ULONG_PTR)0x7FFFFFFFFFFFULL;
WEAK PVOID MmSystemRangeStart = (PVOID)(ULONG_PTR)0x800000000000ULL;
#ifndef _M_ARM
WEAK ULONG64 MmUserProbeAddress = 0x7FFFFFFFF000ULL;
#endif

/* A probe checks alignment and wrap-around */
WEAK VOID NTAPI ProbeForRead(const VOID *Address, SIZE_T Length, ULONG Alignment)
{
    if (!Length)
        return;
    if ((ULONG_PTR)Address & (Alignment - 1))
        ExRaiseDatatypeMisalignment();
    if ((ULONG_PTR)Address + Length < (ULONG_PTR)Address)
        ExRaiseAccessViolation();
}
WEAK VOID NTAPI ProbeForWrite(PVOID Address, SIZE_T Length, ULONG Alignment) { ProbeForRead(Address, Length, Alignment); }
WEAK VOID NTAPI ExRaiseAccessViolation(VOID) { HostSehRaise(STATUS_ACCESS_VIOLATION, __builtin_return_address(0)); }
WEAK VOID NTAPI ExRaiseDatatypeMisalignment(VOID) { HostSehRaise(STATUS_DATATYPE_MISALIGNMENT, __builtin_return_address(0)); }

/* IRQL and spin locks: the IRQL is tracked per thread, a lock word is 1 while held */
WEAK VOID KefAcquireSpinLockAtDpcLevel(PKSPIN_LOCK SpinLock)
{
    if (KeGetCurrentIrql() < DISPATCH_LEVEL)
        HostFail("spin lock %p acquired below DISPATCH_LEVEL", (void *)SpinLock);
    if (__atomic_exchange_n(SpinLock, 1, __ATOMIC_ACQUIRE))
        HostFail("spin lock %p acquired while held", (void *)SpinLock);
}
WEAK VOID KefReleaseSpinLockFromDpcLevel(PKSPIN_LOCK SpinLock)
{
    if (!__atomic_exchange_n(SpinLock, 0, __ATOMIC_RELEASE))
        HostFail("spin lock %p released while free", (void *)SpinLock);
}
WEAK VOID KeAcquireSpinLockAtDpcLevel(PKSPIN_LOCK SpinLock) { KefAcquireSpinLockAtDpcLevel(SpinLock); }
WEAK VOID KeReleaseSpinLockFromDpcLevel(PKSPIN_LOCK SpinLock) { KefReleaseSpinLockFromDpcLevel(SpinLock); }
WEAK BOOLEAN FASTCALL KeTestSpinLock(PKSPIN_LOCK SpinLock) { return __atomic_load_n(SpinLock, __ATOMIC_ACQUIRE) == 0; }
WEAK BOOLEAN KeTryToAcquireSpinLockAtDpcLevel(PKSPIN_LOCK SpinLock) { return !__atomic_exchange_n(SpinLock, 1, __ATOMIC_ACQUIRE); }
WEAK KIRQL KeAcquireSpinLockRaiseToDpc(PKSPIN_LOCK SpinLock) { KIRQL Old = KfRaiseIrql(DISPATCH_LEVEL); KefAcquireSpinLockAtDpcLevel(SpinLock); return Old; }
WEAK VOID KeReleaseSpinLock(PKSPIN_LOCK SpinLock, KIRQL NewIrql) { KefReleaseSpinLockFromDpcLevel(SpinLock); KeLowerIrql(NewIrql); }
WEAK KIRQL KeAcquireSpinLockForDpc(PKSPIN_LOCK SpinLock) { return KeAcquireSpinLockRaiseToDpc(SpinLock); }
WEAK VOID KeReleaseSpinLockForDpc(PKSPIN_LOCK SpinLock, KIRQL OldIrql) { KeReleaseSpinLock(SpinLock, OldIrql); }
WEAK VOID KeAcquireInStackQueuedSpinLock(PKSPIN_LOCK SpinLock, PKLOCK_QUEUE_HANDLE LockHandle) { LockHandle->LockQueue.Lock = SpinLock; LockHandle->OldIrql = KeAcquireSpinLockRaiseToDpc(SpinLock); }
WEAK VOID KeReleaseInStackQueuedSpinLock(PKLOCK_QUEUE_HANDLE LockHandle) { KeReleaseSpinLock(LockHandle->LockQueue.Lock, LockHandle->OldIrql); }
WEAK VOID KeAcquireInStackQueuedSpinLockAtDpcLevel(PKSPIN_LOCK SpinLock, PKLOCK_QUEUE_HANDLE LockHandle) { LockHandle->LockQueue.Lock = SpinLock; KefAcquireSpinLockAtDpcLevel(SpinLock); }
WEAK VOID KeReleaseInStackQueuedSpinLockFromDpcLevel(PKLOCK_QUEUE_HANDLE LockHandle) { KefReleaseSpinLockFromDpcLevel(LockHandle->LockQueue.Lock); }
WEAK VOID KeAcquireInStackQueuedSpinLockForDpc(PKSPIN_LOCK SpinLock, PKLOCK_QUEUE_HANDLE LockHandle) { KeAcquireInStackQueuedSpinLock(SpinLock, LockHandle); }
WEAK VOID KeReleaseInStackQueuedSpinLockForDpc(PKLOCK_QUEUE_HANDLE LockHandle) { KeReleaseInStackQueuedSpinLock(LockHandle); }
static KSPIN_LOCK HostCancelLock, HostInterruptLock;
WEAK VOID IoAcquireCancelSpinLock(PKIRQL Irql) { *Irql = KeAcquireSpinLockRaiseToDpc(&HostCancelLock); }
WEAK VOID IoReleaseCancelSpinLock(KIRQL Irql) { KeReleaseSpinLock(&HostCancelLock, Irql); }
WEAK KIRQL KeAcquireInterruptSpinLock(PKINTERRUPT Interrupt) { KIRQL Old; (void)Interrupt; Old = KfRaiseIrql(HIGH_LEVEL); KefAcquireSpinLockAtDpcLevel(&HostInterruptLock); return Old; }
WEAK VOID KeReleaseInterruptSpinLock(PKINTERRUPT Interrupt, KIRQL OldIrql) { (void)Interrupt; KefReleaseSpinLockFromDpcLevel(&HostInterruptLock); KeLowerIrql(OldIrql); }
WEAK BOOLEAN KeSynchronizeExecution(PKINTERRUPT Interrupt, PKSYNCHRONIZE_ROUTINE Routine, PVOID Context)
{
    KIRQL Old = KeAcquireInterruptSpinLock(Interrupt);
    BOOLEAN Result = Routine(Context);
    KeReleaseInterruptSpinLock(Interrupt, Old);
    return Result;
}

/* Time */
WEAK VOID KeStallExecutionProcessor(ULONG MicroSeconds) { HostSetInterruptTime(KeQueryInterruptTime() + (ULONGLONG)MicroSeconds * 10); }
WEAK ULONGLONG KeQueryInterruptTimePrecise(PULONG64 QpcTimeStamp) { if (QpcTimeStamp) *QpcTimeStamp = KeQueryInterruptTime(); return KeQueryInterruptTime(); }
WEAK ULONGLONG KeQueryUnbiasedInterruptTime(VOID) { return KeQueryInterruptTime(); }
WEAK VOID KeQuerySystemTimePrecise(PLARGE_INTEGER CurrentTime) { KeQuerySystemTime(CurrentTime); }
WEAK ULONG KeQueryTimeIncrement(VOID) { return 156250; }
WEAK LARGE_INTEGER KeQueryPerformanceCounter(PLARGE_INTEGER Frequency) { LARGE_INTEGER Counter; if (Frequency) Frequency->QuadPart = 10000000; Counter.QuadPart = (LONGLONG)KeQueryInterruptTime(); return Counter; }

/* Dispatcher objects: a wait that would block fails the test, since a host test never waits on time */
WEAK VOID KeInitializeEvent(PRKEVENT Event, EVENT_TYPE Type, BOOLEAN State) { memset(Event, 0, sizeof(*Event)); Event->Header.Type = (UCHAR)Type; Event->Header.SignalState = State; InitializeListHead(&Event->Header.WaitListHead); }
WEAK LONG KeSetEvent(PRKEVENT Event, KPRIORITY Increment, BOOLEAN Wait) { (void)Increment; (void)Wait; return __atomic_exchange_n(&Event->Header.SignalState, 1, __ATOMIC_SEQ_CST); }
WEAK LONG KeResetEvent(PRKEVENT Event) { return __atomic_exchange_n(&Event->Header.SignalState, 0, __ATOMIC_SEQ_CST); }
WEAK VOID KeClearEvent(PRKEVENT Event) { Event->Header.SignalState = 0; }
WEAK LONG KeReadStateEvent(PRKEVENT Event) { return Event->Header.SignalState; }
WEAK LONG KePulseEvent(PRKEVENT Event, KPRIORITY Increment, BOOLEAN Wait) { (void)Increment; (void)Wait; return __atomic_exchange_n(&Event->Header.SignalState, 0, __ATOMIC_SEQ_CST); }
WEAK VOID KeInitializeSemaphore(PRKSEMAPHORE Semaphore, LONG Count, LONG Limit) { memset(Semaphore, 0, sizeof(*Semaphore)); Semaphore->Header.Type = 5; Semaphore->Header.SignalState = Count; Semaphore->Limit = Limit; InitializeListHead(&Semaphore->Header.WaitListHead); }
WEAK LONG KeReleaseSemaphore(PRKSEMAPHORE Semaphore, KPRIORITY Increment, LONG Adjustment, BOOLEAN Wait)
{
    LONG Old = Semaphore->Header.SignalState;
    (void)Increment;
    (void)Wait;
    if (Old + Adjustment > Semaphore->Limit)
        ExRaiseStatus(STATUS_SEMAPHORE_LIMIT_EXCEEDED);
    Semaphore->Header.SignalState = Old + Adjustment;
    return Old;
}
WEAK LONG KeReadStateSemaphore(PRKSEMAPHORE Semaphore) { return Semaphore->Header.SignalState; }
WEAK VOID KeInitializeMutex(PRKMUTEX Mutex, ULONG Level) { (void)Level; memset(Mutex, 0, sizeof(*Mutex)); Mutex->Header.Type = 2; Mutex->Header.SignalState = 1; InitializeListHead(&Mutex->Header.WaitListHead); }
WEAK LONG KeReleaseMutex(PRKMUTEX Mutex, BOOLEAN Wait)
{
    LONG Old = Mutex->Header.SignalState;
    (void)Wait;
    /* A test's own wait routine takes the signal and may leave the owner unnamed */
    if (Old > 0 || (Mutex->OwnerThread != NULL && Mutex->OwnerThread != KeGetCurrentThread()))
        HostFail("mutex %p released by a thread that does not own it", (void *)Mutex);
    if (Old == 0)
        Mutex->OwnerThread = NULL;
    Mutex->Header.SignalState = Old + 1;
    return Old;
}
WEAK LONG KeReadStateMutex(PRKMUTEX Mutex) { return Mutex->Header.SignalState; }
WEAK NTSTATUS KeWaitForSingleObject(PVOID Object, KWAIT_REASON WaitReason, KPROCESSOR_MODE WaitMode, BOOLEAN Alertable, PLARGE_INTEGER Timeout)
{
    PDISPATCHER_HEADER Header = Object;
    (void)WaitReason;
    (void)WaitMode;
    (void)Alertable;
    HostWaitCalls++;
    if (Header->SignalState <= 0 && !(Header->Type == 2 && ((PRKMUTEX)Object)->OwnerThread == KeGetCurrentThread()))
    {
        if (Timeout && Timeout->QuadPart == 0)
            return STATUS_TIMEOUT;
        HostFail("wait on unsignalled object %p would block", Object);
    }
    if (Header->Type == 2)
        ((PRKMUTEX)Object)->OwnerThread = KeGetCurrentThread();
    if (Header->Type == SynchronizationEvent || Header->Type == 2 || Header->Type == 5)
        Header->SignalState--;
    return STATUS_SUCCESS;
}
WEAK NTSTATUS KeWaitForMultipleObjects(ULONG Count, PVOID Object[], WAIT_TYPE WaitType, KWAIT_REASON WaitReason, KPROCESSOR_MODE WaitMode, BOOLEAN Alertable, PLARGE_INTEGER Timeout, PKWAIT_BLOCK WaitBlockArray)
{
    ULONG i;
    (void)WaitBlockArray;
    for (i = 0; i < Count; i++)
    {
        if (((PDISPATCHER_HEADER)Object[i])->SignalState > 0 && WaitType == WaitAny)
            return KeWaitForSingleObject(Object[i], WaitReason, WaitMode, Alertable, Timeout) == STATUS_SUCCESS ? (NTSTATUS)(STATUS_WAIT_0 + i) : STATUS_TIMEOUT;
    }
    if (WaitType == WaitAll)
    {
        for (i = 0; i < Count; i++)
            KeWaitForSingleObject(Object[i], WaitReason, WaitMode, Alertable, Timeout);
        return STATUS_SUCCESS;
    }
    if (Timeout && Timeout->QuadPart == 0)
        return STATUS_TIMEOUT;
    HostFail("wait on %u unsignalled objects would block", Count);
    return STATUS_UNSUCCESSFUL;
}
WEAK NTSTATUS KeDelayExecutionThread(KPROCESSOR_MODE WaitMode, BOOLEAN Alertable, PLARGE_INTEGER Interval)
{
    (void)WaitMode;
    (void)Alertable;
    HostDelayCalls++;
    if (Interval->QuadPart < 0)
        HostSetInterruptTime(KeQueryInterruptTime() + (ULONGLONG)-Interval->QuadPart);
    return STATUS_SUCCESS;
}

/* DPCs and timers only record their state; a test runs them */
WEAK VOID KeInitializeDpc(PRKDPC Dpc, PKDEFERRED_ROUTINE DeferredRoutine, PVOID DeferredContext) { memset(Dpc, 0, sizeof(*Dpc)); Dpc->Type = 19; Dpc->DeferredRoutine = DeferredRoutine; Dpc->DeferredContext = DeferredContext; }
WEAK VOID KeInitializeThreadedDpc(PRKDPC Dpc, PKDEFERRED_ROUTINE DeferredRoutine, PVOID DeferredContext) { KeInitializeDpc(Dpc, DeferredRoutine, DeferredContext); Dpc->Type = 24; }
WEAK BOOLEAN KeInsertQueueDpc(PRKDPC Dpc, PVOID SystemArgument1, PVOID SystemArgument2)
{
    if (Dpc->DpcData)
        return FALSE;
    Dpc->DpcData = (PVOID)1;
    Dpc->SystemArgument1 = SystemArgument1;
    Dpc->SystemArgument2 = SystemArgument2;
    return TRUE;
}
WEAK BOOLEAN KeRemoveQueueDpc(PRKDPC Dpc) { BOOLEAN Queued = Dpc->DpcData != NULL; Dpc->DpcData = NULL; return Queued; }
WEAK VOID KeFlushQueuedDpcs(VOID) { }
WEAK VOID KeSetImportanceDpc(PRKDPC Dpc, KDPC_IMPORTANCE Importance) { Dpc->Importance = (UCHAR)Importance; }
WEAK VOID KeSetTargetProcessorDpc(PRKDPC Dpc, CCHAR Number) { Dpc->Number = (USHORT)Number; }
VOID HostRunDpc(PRKDPC Dpc)
{
    KIRQL Old;
    if (!Dpc->DpcData)
        HostFail("DPC %p run while not queued", (void *)Dpc);
    Dpc->DpcData = NULL;
    Old = KfRaiseIrql(DISPATCH_LEVEL);
    Dpc->DeferredRoutine(Dpc, Dpc->DeferredContext, Dpc->SystemArgument1, Dpc->SystemArgument2);
    KeLowerIrql(Old);
}
WEAK VOID KeInitializeTimerEx(PKTIMER Timer, TIMER_TYPE Type) { memset(Timer, 0, sizeof(*Timer)); Timer->Header.Type = (UCHAR)(8 + Type); InitializeListHead(&Timer->Header.WaitListHead); }
WEAK VOID KeInitializeTimer(PKTIMER Timer) { KeInitializeTimerEx(Timer, NotificationTimer); }
WEAK BOOLEAN KeSetTimerEx(PKTIMER Timer, LARGE_INTEGER DueTime, LONG Period, PKDPC Dpc)
{
    BOOLEAN Inserted = Timer->Header.Inserted != 0;
    Timer->Header.Inserted = 1;
    Timer->Header.SignalState = 0;
    Timer->DueTime.QuadPart = (ULONGLONG)DueTime.QuadPart;
    Timer->Period = Period;
    Timer->Dpc = Dpc;
    return Inserted;
}
WEAK BOOLEAN KeSetTimer(PKTIMER Timer, LARGE_INTEGER DueTime, PKDPC Dpc) { return KeSetTimerEx(Timer, DueTime, 0, Dpc); }
WEAK BOOLEAN KeSetCoalescableTimer(PKTIMER Timer, LARGE_INTEGER DueTime, ULONG Period, ULONG TolerableDelay, PKDPC Dpc) { (void)TolerableDelay; return KeSetTimerEx(Timer, DueTime, (LONG)Period, Dpc); }
WEAK BOOLEAN KeCancelTimer(PKTIMER Timer) { BOOLEAN Inserted = Timer->Header.Inserted != 0; Timer->Header.Inserted = 0; return Inserted; }
WEAK BOOLEAN KeReadStateTimer(PKTIMER Timer) { return Timer->Header.SignalState != 0; }
VOID HostExpireTimer(PKTIMER Timer)
{
    if (!Timer->Header.Inserted)
        HostFail("timer %p expired while not set", (void *)Timer);
    Timer->Header.Inserted = Timer->Period != 0;
    Timer->Header.SignalState = 1;
    if (Timer->Dpc)
        KeInsertQueueDpc(Timer->Dpc, NULL, NULL);
}
BOOLEAN HostTimerSet(PKTIMER Timer) { return Timer->Header.Inserted != 0; }

WEAK VOID KeInitializeDeviceQueue(PKDEVICE_QUEUE DeviceQueue) { memset(DeviceQueue, 0, sizeof(*DeviceQueue)); InitializeListHead(&DeviceQueue->DeviceListHead); }
WEAK BOOLEAN KeInsertDeviceQueue(PKDEVICE_QUEUE DeviceQueue, PKDEVICE_QUEUE_ENTRY Entry)
{
    if (!DeviceQueue->Busy)
    {
        DeviceQueue->Busy = TRUE;
        Entry->Inserted = FALSE;
        return FALSE;
    }
    InsertTailList(&DeviceQueue->DeviceListHead, &Entry->DeviceListEntry);
    Entry->Inserted = TRUE;
    return TRUE;
}
WEAK BOOLEAN KeInsertByKeyDeviceQueue(PKDEVICE_QUEUE DeviceQueue, PKDEVICE_QUEUE_ENTRY Entry, ULONG SortKey)
{
    PLIST_ENTRY Next;
    Entry->SortKey = SortKey;
    if (!DeviceQueue->Busy)
    {
        DeviceQueue->Busy = TRUE;
        Entry->Inserted = FALSE;
        return FALSE;
    }
    for (Next = DeviceQueue->DeviceListHead.Flink; Next != &DeviceQueue->DeviceListHead; Next = Next->Flink)
        if (CONTAINING_RECORD(Next, KDEVICE_QUEUE_ENTRY, DeviceListEntry)->SortKey > SortKey)
            break;
    InsertTailList(Next, &Entry->DeviceListEntry);
    Entry->Inserted = TRUE;
    return TRUE;
}
WEAK PKDEVICE_QUEUE_ENTRY KeRemoveDeviceQueue(PKDEVICE_QUEUE DeviceQueue)
{
    PKDEVICE_QUEUE_ENTRY Entry;
    if (IsListEmpty(&DeviceQueue->DeviceListHead))
    {
        DeviceQueue->Busy = FALSE;
        return NULL;
    }
    Entry = CONTAINING_RECORD(RemoveHeadList(&DeviceQueue->DeviceListHead), KDEVICE_QUEUE_ENTRY, DeviceListEntry);
    Entry->Inserted = FALSE;
    return Entry;
}
WEAK PKDEVICE_QUEUE_ENTRY KeRemoveByKeyDeviceQueue(PKDEVICE_QUEUE DeviceQueue, ULONG SortKey) { (void)SortKey; return KeRemoveDeviceQueue(DeviceQueue); }
WEAK BOOLEAN KeRemoveEntryDeviceQueue(PKDEVICE_QUEUE DeviceQueue, PKDEVICE_QUEUE_ENTRY Entry) { (void)DeviceQueue; if (!Entry->Inserted) return FALSE; RemoveEntryList(&Entry->DeviceListEntry); Entry->Inserted = FALSE; return TRUE; }

WEAK ULONG KeGetCurrentProcessorNumberEx(PPROCESSOR_NUMBER ProcNumber) { if (ProcNumber) memset(ProcNumber, 0, sizeof(*ProcNumber)); return 0; }
WEAK ULONG KeQueryActiveProcessorCount(PKAFFINITY ActiveProcessors) { if (ActiveProcessors) *ActiveProcessors = 1; return (ULONG)KeNumberProcessors; }
WEAK ULONG KeQueryActiveProcessorCountEx(USHORT GroupNumber) { (void)GroupNumber; return (ULONG)KeNumberProcessors; }
WEAK KAFFINITY KeQueryActiveProcessors(VOID) { return ((KAFFINITY)1 << KeNumberProcessors) - 1; }
WEAK ULONG KeQueryMaximumProcessorCount(VOID) { return (ULONG)KeNumberProcessors; }
WEAK ULONG KeQueryMaximumProcessorCountEx(USHORT GroupNumber) { (void)GroupNumber; return (ULONG)KeNumberProcessors; }
static _Thread_local LONG HostCriticalRegions;
WEAK VOID KeEnterCriticalRegion(VOID) { HostCriticalRegions++; }
WEAK VOID KeLeaveCriticalRegion(VOID) { HostCriticalRegions--; }
WEAK BOOLEAN KeAreApcsDisabled(VOID) { return HostCriticalRegions != 0 || KeGetCurrentIrql() >= APC_LEVEL; }
WEAK VOID KeEnterGuardedRegion(VOID) { }
WEAK VOID KeLeaveGuardedRegion(VOID) { }
WEAK BOOLEAN KeAreAllApcsDisabled(VOID) { return KeGetCurrentIrql() >= APC_LEVEL; }
WEAK BOOLEAN KeRegisterBugCheckCallback(PKBUGCHECK_CALLBACK_RECORD Record, PKBUGCHECK_CALLBACK_ROUTINE Routine, PVOID Buffer, ULONG Length, PUCHAR Component) { Record->CallbackRoutine = Routine; Record->Buffer = Buffer; Record->Length = Length; Record->Component = Component; Record->State = 1; return TRUE; }
WEAK BOOLEAN KeDeregisterBugCheckCallback(PKBUGCHECK_CALLBACK_RECORD Record) { BOOLEAN Was = Record->State == 1; Record->State = 0; return Was; }
WEAK VOID KeInitializeGuardedMutex(PKGUARDED_MUTEX Mutex) { memset(Mutex, 0, sizeof(*Mutex)); Mutex->Count = GM_LOCK_BIT; }
WEAK VOID KeAcquireGuardedMutex(PKGUARDED_MUTEX Mutex) { if (!(__atomic_fetch_and(&Mutex->Count, ~GM_LOCK_BIT, __ATOMIC_SEQ_CST) & GM_LOCK_BIT)) HostFail("guarded mutex %p acquired while held", (void *)Mutex); Mutex->Owner = KeGetCurrentThread(); }
WEAK VOID KeReleaseGuardedMutex(PKGUARDED_MUTEX Mutex) { Mutex->Owner = NULL; if (__atomic_fetch_or(&Mutex->Count, GM_LOCK_BIT, __ATOMIC_SEQ_CST) & GM_LOCK_BIT) HostFail("guarded mutex %p released while free", (void *)Mutex); }
WEAK BOOLEAN KeTryToAcquireGuardedMutex(PKGUARDED_MUTEX Mutex) { if (!(__atomic_fetch_and(&Mutex->Count, ~GM_LOCK_BIT, __ATOMIC_SEQ_CST) & GM_LOCK_BIT)) return FALSE; Mutex->Owner = KeGetCurrentThread(); return TRUE; }
WEAK VOID KeAcquireGuardedMutexUnsafe(PKGUARDED_MUTEX Mutex) { KeAcquireGuardedMutex(Mutex); }
WEAK VOID KeReleaseGuardedMutexUnsafe(PKGUARDED_MUTEX Mutex) { KeReleaseGuardedMutex(Mutex); }
WEAK VOID ExAcquireFastMutexUnsafe(PFAST_MUTEX Mutex) { if (!(__atomic_fetch_and(&Mutex->Count, ~FM_LOCK_BIT, __ATOMIC_SEQ_CST) & FM_LOCK_BIT)) HostFail("fast mutex %p acquired while held", (void *)Mutex); Mutex->Owner = KeGetCurrentThread(); }
WEAK VOID ExReleaseFastMutexUnsafe(PFAST_MUTEX Mutex) { Mutex->Owner = NULL; if (__atomic_fetch_or(&Mutex->Count, FM_LOCK_BIT, __ATOMIC_SEQ_CST) & FM_LOCK_BIT) HostFail("fast mutex %p released while free", (void *)Mutex); }
WEAK VOID ExAcquireFastMutex(PFAST_MUTEX Mutex) { KIRQL Old = KfRaiseIrql(APC_LEVEL); ExAcquireFastMutexUnsafe(Mutex); Mutex->OldIrql = Old; }
WEAK VOID ExReleaseFastMutex(PFAST_MUTEX Mutex) { KIRQL Old = (KIRQL)Mutex->OldIrql; ExReleaseFastMutexUnsafe(Mutex); KeLowerIrql(Old); }
WEAK BOOLEAN ExTryToAcquireFastMutex(PFAST_MUTEX Mutex) { KIRQL Old; if (!(__atomic_fetch_and(&Mutex->Count, ~FM_LOCK_BIT, __ATOMIC_SEQ_CST) & FM_LOCK_BIT)) return FALSE; Mutex->Owner = KeGetCurrentThread(); Old = KfRaiseIrql(APC_LEVEL); Mutex->OldIrql = Old; return TRUE; }

/* Pool: the C heap; HostPoolFailAfter makes the n-th later allocation fail */
LONG HostPoolFailAfter = -1;
ULONG HostPoolAllocations, HostPoolFrees;
ULONG HostPoolLastType;
static BOOLEAN HostPoolFails(VOID)
{
    if (HostPoolFailAfter < 0)
        return FALSE;
    if (HostPoolFailAfter == 0)
    {
        HostPoolFailAfter = -1;
        return TRUE;
    }
    HostPoolFailAfter--;
    return FALSE;
}
WEAK PVOID ExAllocatePoolWithTag(POOL_TYPE PoolType, SIZE_T NumberOfBytes, ULONG Tag)
{
    PVOID Block;
    (void)Tag;
    HostPoolLastType = PoolType;
    if (HostPoolFails())
        return NULL;
    Block = malloc(NumberOfBytes ? NumberOfBytes : 1);
    if (Block)
    {
        memset(Block, 0xA5, NumberOfBytes);
        HostPoolAllocations++;
    }
    return Block;
}
WEAK PVOID ExAllocatePoolWithQuotaTag(POOL_TYPE PoolType, SIZE_T NumberOfBytes, ULONG Tag) { return ExAllocatePoolWithTag(PoolType, NumberOfBytes, Tag); }
WEAK PVOID ExAllocatePoolWithTagPriority(POOL_TYPE PoolType, SIZE_T NumberOfBytes, ULONG Tag, EX_POOL_PRIORITY Priority) { (void)Priority; return ExAllocatePoolWithTag(PoolType, NumberOfBytes, Tag); }
WEAK PVOID ExAllocatePool2(POOL_FLAGS Flags, SIZE_T NumberOfBytes, ULONG Tag)
{
    PVOID Block = ExAllocatePoolWithTag(NonPagedPool, NumberOfBytes, Tag);
    if (Block && !(Flags & POOL_FLAG_UNINITIALIZED))
        memset(Block, 0, NumberOfBytes);
    return Block;
}
WEAK PVOID ExAllocatePool3(POOL_FLAGS Flags, SIZE_T NumberOfBytes, ULONG Tag, PCPOOL_EXTENDED_PARAMETER ExtendedParameters, ULONG Count) { (void)ExtendedParameters; (void)Count; return ExAllocatePool2(Flags, NumberOfBytes, Tag); }
WEAK VOID ExFreePool(PVOID P)
{
    if (!P)
        HostFail("ExFreePool(NULL)");
    HostPoolFrees++;
    free(P);
}
static PVOID NTAPI HostLookasideAllocate(POOL_TYPE PoolType, SIZE_T NumberOfBytes, ULONG Tag) { return ExAllocatePoolWithTag(PoolType, NumberOfBytes, Tag); }
static VOID NTAPI HostLookasideFree(PVOID Buffer) { ExFreePool(Buffer); }
/* A list of depth 0 that never caches: every allocation goes to the pool, so leaks and failures show */
WEAK VOID ExInitializeNPagedLookasideList(PNPAGED_LOOKASIDE_LIST L, PALLOCATE_FUNCTION Allocate, PFREE_FUNCTION Free, ULONG Flags, SIZE_T Size, ULONG Tag, USHORT Depth)
{
    (void)Flags;
    (void)Depth;
    memset(L, 0, sizeof(*L));
    InitializeSListHead(&L->L.ListHead);
    L->L.Type = NonPagedPool;
    L->L.Size = (ULONG)Size;
    L->L.Tag = Tag;
    L->L.Depth = 0;
    L->L.MaximumDepth = 0;
    L->L.Allocate = Allocate ? Allocate : HostLookasideAllocate;
    L->L.Free = Free ? Free : HostLookasideFree;
}
WEAK VOID ExDeleteNPagedLookasideList(PNPAGED_LOOKASIDE_LIST L)
{
    PSLIST_ENTRY Entry;
    while ((Entry = InterlockedPopEntrySList(&L->L.ListHead)) != NULL)
        L->L.Free(Entry);
}
WEAK VOID ExInitializePagedLookasideList(PPAGED_LOOKASIDE_LIST L, PALLOCATE_FUNCTION Allocate, PFREE_FUNCTION Free, ULONG Flags, SIZE_T Size, ULONG Tag, USHORT Depth) { ExInitializeNPagedLookasideList((PNPAGED_LOOKASIDE_LIST)L, Allocate, Free, Flags, Size, Tag, Depth); L->L.Type = PagedPool; }
WEAK VOID ExDeletePagedLookasideList(PPAGED_LOOKASIDE_LIST L) { ExDeleteNPagedLookasideList((PNPAGED_LOOKASIDE_LIST)L); }

/* Executive resources, push locks and rundown protection: counts only */
WEAK NTSTATUS ExInitializeResourceLite(PERESOURCE Resource) { memset(Resource, 0, sizeof(*Resource)); return STATUS_SUCCESS; }
WEAK NTSTATUS ExDeleteResourceLite(PERESOURCE Resource) { if (Resource->ActiveCount) HostFail("resource %p deleted while held", (void *)Resource); return STATUS_SUCCESS; }
WEAK BOOLEAN ExAcquireResourceExclusiveLite(PERESOURCE Resource, BOOLEAN Wait)
{
    if (Resource->ActiveCount && !(Resource->Flag & 0x80 && Resource->OwnerEntry.OwnerThread == (ERESOURCE_THREAD)KeGetCurrentThread()))
    {
        if (!Wait)
            return FALSE;
        HostFail("exclusive acquire of resource %p would block", (void *)Resource);
    }
    Resource->ActiveCount++;
    Resource->Flag |= 0x80;
    Resource->OwnerEntry.OwnerThread = (ERESOURCE_THREAD)KeGetCurrentThread();
    return TRUE;
}
WEAK BOOLEAN ExAcquireResourceSharedLite(PERESOURCE Resource, BOOLEAN Wait)
{
    if ((Resource->Flag & 0x80) && Resource->OwnerEntry.OwnerThread != (ERESOURCE_THREAD)KeGetCurrentThread())
    {
        if (!Wait)
            return FALSE;
        HostFail("shared acquire of resource %p would block", (void *)Resource);
    }
    Resource->ActiveCount++;
    Resource->ActiveEntries++;
    return TRUE;
}
WEAK BOOLEAN ExAcquireSharedStarveExclusive(PERESOURCE Resource, BOOLEAN Wait) { return ExAcquireResourceSharedLite(Resource, Wait); }
WEAK BOOLEAN ExAcquireSharedWaitForExclusive(PERESOURCE Resource, BOOLEAN Wait) { return ExAcquireResourceSharedLite(Resource, Wait); }
WEAK VOID ExReleaseResourceLite(PERESOURCE Resource)
{
    if (!Resource->ActiveCount)
        HostFail("resource %p released while free", (void *)Resource);
    if (!(Resource->Flag & 0x80))
        Resource->ActiveEntries--;
    if (!--Resource->ActiveCount)
    {
        Resource->Flag &= ~0x80;
        Resource->OwnerEntry.OwnerThread = 0;
        Resource->ActiveEntries = 0;
    }
}
WEAK VOID ExReleaseResourceForThreadLite(PERESOURCE Resource, ERESOURCE_THREAD Thread) { (void)Thread; ExReleaseResourceLite(Resource); }
WEAK BOOLEAN ExIsResourceAcquiredExclusiveLite(PERESOURCE Resource) { return (Resource->Flag & 0x80) && Resource->OwnerEntry.OwnerThread == (ERESOURCE_THREAD)KeGetCurrentThread(); }
WEAK ULONG ExIsResourceAcquiredSharedLite(PERESOURCE Resource) { return (ULONG)Resource->ActiveCount; }
WEAK PVOID ExEnterCriticalRegionAndAcquireResourceExclusive(PERESOURCE Resource) { ExAcquireResourceExclusiveLite(Resource, TRUE); return NULL; }
WEAK PVOID ExEnterCriticalRegionAndAcquireResourceShared(PERESOURCE Resource) { ExAcquireResourceSharedLite(Resource, TRUE); return NULL; }
WEAK VOID ExReleaseResourceAndLeaveCriticalRegion(PERESOURCE Resource) { ExReleaseResourceLite(Resource); }
WEAK VOID ExConvertExclusiveToSharedLite(PERESOURCE Resource) { Resource->Flag &= ~0x80; Resource->ActiveEntries = (ULONG)Resource->ActiveCount; }
/* A push lock is a word here: 1 held exclusive, a multiple of 0x10 held shared */
WEAK VOID ExInitializePushLock(PEX_PUSH_LOCK PushLock) { *PushLock = 0; }
WEAK VOID ExAcquirePushLockExclusiveEx(PEX_PUSH_LOCK PushLock, ULONG Flags) { (void)Flags; if (*PushLock) HostFail("exclusive push lock %p acquire would block", (void *)PushLock); *PushLock = 1; }
WEAK VOID ExAcquirePushLockSharedEx(PEX_PUSH_LOCK PushLock, ULONG Flags) { (void)Flags; if (*PushLock & 1) HostFail("shared push lock %p acquire would block", (void *)PushLock); *PushLock += 0x10; }
WEAK BOOLEAN ExTryAcquirePushLockExclusiveEx(PEX_PUSH_LOCK PushLock, ULONG Flags) { (void)Flags; if (*PushLock) return FALSE; *PushLock = 1; return TRUE; }
WEAK BOOLEAN ExTryAcquirePushLockSharedEx(PEX_PUSH_LOCK PushLock, ULONG Flags) { (void)Flags; if (*PushLock & 1) return FALSE; *PushLock += 0x10; return TRUE; }
WEAK VOID ExReleasePushLockExclusiveEx(PEX_PUSH_LOCK PushLock, ULONG Flags) { (void)Flags; if (*PushLock != 1) HostFail("push lock %p released while not held exclusive", (void *)PushLock); *PushLock = 0; }
WEAK VOID ExReleasePushLockSharedEx(PEX_PUSH_LOCK PushLock, ULONG Flags) { (void)Flags; if (*PushLock < 0x10) HostFail("push lock %p released while not held shared", (void *)PushLock); *PushLock -= 0x10; }
WEAK BOOLEAN ExAcquireRundownProtection(PEX_RUNDOWN_REF RunRef) { if (RunRef->Count & 1) return FALSE; RunRef->Count += 2; return TRUE; }
WEAK VOID ExReleaseRundownProtection(PEX_RUNDOWN_REF RunRef) { if (RunRef->Count < 2) HostFail("rundown %p released while not acquired", (void *)RunRef); RunRef->Count -= 2; }
WEAK VOID ExWaitForRundownProtectionRelease(PEX_RUNDOWN_REF RunRef) { if (RunRef->Count & ~(ULONG_PTR)1) HostFail("rundown %p wait would block", (void *)RunRef); RunRef->Count = 1; }
WEAK VOID ExRundownCompleted(PEX_RUNDOWN_REF RunRef) { RunRef->Count = 1; }
WEAK VOID ExInitializeRundownProtection(PEX_RUNDOWN_REF RunRef) { RunRef->Count = 0; }
WEAK VOID ExReInitializeRundownProtection(PEX_RUNDOWN_REF RunRef) { RunRef->Count = 0; }

/* Lists under a lock */
WEAK PLIST_ENTRY ExfInterlockedInsertTailList(PLIST_ENTRY ListHead, PLIST_ENTRY Entry, PKSPIN_LOCK Lock)
{
    KIRQL Old = KeAcquireSpinLockRaiseToDpc(Lock);
    PLIST_ENTRY First = IsListEmpty(ListHead) ? NULL : ListHead->Blink;
    InsertTailList(ListHead, Entry);
    KeReleaseSpinLock(Lock, Old);
    return First;
}
WEAK PLIST_ENTRY ExfInterlockedInsertHeadList(PLIST_ENTRY ListHead, PLIST_ENTRY Entry, PKSPIN_LOCK Lock)
{
    KIRQL Old = KeAcquireSpinLockRaiseToDpc(Lock);
    PLIST_ENTRY First = IsListEmpty(ListHead) ? NULL : ListHead->Flink;
    InsertHeadList(ListHead, Entry);
    KeReleaseSpinLock(Lock, Old);
    return First;
}
WEAK PLIST_ENTRY ExfInterlockedRemoveHeadList(PLIST_ENTRY ListHead, PKSPIN_LOCK Lock)
{
    KIRQL Old = KeAcquireSpinLockRaiseToDpc(Lock);
    PLIST_ENTRY Entry = IsListEmpty(ListHead) ? NULL : RemoveHeadList(ListHead);
    KeReleaseSpinLock(Lock, Old);
    return Entry;
}
WEAK PSINGLE_LIST_ENTRY ExInterlockedPushEntryList(PSINGLE_LIST_ENTRY ListHead, PSINGLE_LIST_ENTRY Entry, PKSPIN_LOCK Lock)
{
    KIRQL Old = KeAcquireSpinLockRaiseToDpc(Lock);
    PSINGLE_LIST_ENTRY First = ListHead->Next;
    PushEntryList(ListHead, Entry);
    KeReleaseSpinLock(Lock, Old);
    return First;
}
WEAK PSINGLE_LIST_ENTRY ExInterlockedPopEntryList(PSINGLE_LIST_ENTRY ListHead, PKSPIN_LOCK Lock)
{
    KIRQL Old = KeAcquireSpinLockRaiseToDpc(Lock);
    PSINGLE_LIST_ENTRY Entry = PopEntryList(ListHead);
    KeReleaseSpinLock(Lock, Old);
    return Entry;
}
/* The first entry and the depth of a list header, which 32-bit headers lay out in their own way */
#ifdef _WIN64
#define HOST_SLIST_FIRST(ListHead) (*(PSLIST_ENTRY *)&(ListHead)->Region)
#define HOST_SLIST_DEPTH(ListHead) (ListHead)->Alignment
#else
#define HOST_SLIST_FIRST(ListHead) (*(PSLIST_ENTRY *)&(ListHead)->Next)
#define HOST_SLIST_DEPTH(ListHead) (ListHead)->Depth
#endif
WEAK PSLIST_ENTRY ExpInterlockedPushEntrySList(PSLIST_HEADER ListHead, PSLIST_ENTRY Entry)
{
    PSLIST_ENTRY First = HOST_SLIST_FIRST(ListHead);
    Entry->Next = First;
    HOST_SLIST_FIRST(ListHead) = Entry;
    HOST_SLIST_DEPTH(ListHead)++;
    return First;
}
WEAK PSLIST_ENTRY ExpInterlockedPopEntrySList(PSLIST_HEADER ListHead)
{
    PSLIST_ENTRY First = HOST_SLIST_FIRST(ListHead);
    if (First)
    {
        HOST_SLIST_FIRST(ListHead) = First->Next;
        HOST_SLIST_DEPTH(ListHead)--;
    }
    return First;
}
WEAK PSLIST_ENTRY ExpInterlockedFlushSList(PSLIST_HEADER ListHead) { PSLIST_ENTRY First = HOST_SLIST_FIRST(ListHead); HOST_SLIST_FIRST(ListHead) = NULL; HOST_SLIST_DEPTH(ListHead) = 0; return First; }
WEAK USHORT ExQueryDepthSList(PSLIST_HEADER ListHead) { return (USHORT)HOST_SLIST_DEPTH(ListHead); }
WEAK VOID NTAPI RtlInitializeSListHead(PSLIST_HEADER ListHead) { HOST_SLIST_DEPTH(ListHead) = 0; HOST_SLIST_FIRST(ListHead) = NULL; }
#if defined(_WIN64) && !defined(_NTSYSTEM_) && (defined(_NTDRIVER_) || defined(_NTDDK_) || defined(_NTIFS_) || defined(_NTHAL_) || !defined(_NTOSP_))
/* Outside the kernel image the 64-bit headers import this routine instead of expanding it */
WEAK VOID InitializeSListHead(PSLIST_HEADER ListHead) { RtlInitializeSListHead(ListHead); }
#endif

/* A host thread has no processor context the kernel could use: the capture is empty */
WEAK VOID NTAPI RtlCaptureContext(PCONTEXT ContextRecord) { RtlZeroMemory(ContextRecord, sizeof(*ContextRecord)); }

/* No APC is ever queued to a host thread */
WEAK VOID NTAPI KiCheckForKernelApcDelivery(VOID) { }

/* A gate: the dispatcher header a guarded mutex waits on, unsignaled */
WEAK VOID FASTCALL KeInitializeGate(PKGATE Gate)
{
    RtlZeroMemory(Gate, sizeof(*Gate));
    InitializeListHead(&Gate->Header.WaitListHead);
}

/* Work items queue on the host until HostRunWorkItems runs them */
typedef struct _HOST_WORK_ITEM { LIST_ENTRY Link; PDEVICE_OBJECT DeviceObject; PIO_WORKITEM_ROUTINE Routine; PIO_WORKITEM_ROUTINE_EX RoutineEx; PVOID Context; BOOLEAN Queued; } HOST_WORK_ITEM;
static LIST_ENTRY HostWorkQueue = { &HostWorkQueue, &HostWorkQueue };
static LIST_ENTRY HostExWorkQueue = { &HostExWorkQueue, &HostExWorkQueue };
WEAK PIO_WORKITEM IoAllocateWorkItem(PDEVICE_OBJECT DeviceObject)
{
    HOST_WORK_ITEM *Item = ExAllocatePoolWithTag(NonPagedPool, sizeof(*Item), 'kroW');
    if (Item)
    {
        memset(Item, 0, sizeof(*Item));
        Item->DeviceObject = DeviceObject;
    }
    return (PIO_WORKITEM)Item;
}
WEAK VOID IoFreeWorkItem(PIO_WORKITEM IoWorkItem)
{
    if (((HOST_WORK_ITEM *)IoWorkItem)->Queued)
        HostFail("work item %p freed while queued", (void *)IoWorkItem);
    ExFreePool(IoWorkItem);
}
WEAK ULONG IoSizeofWorkItem(VOID) { return sizeof(HOST_WORK_ITEM); }
WEAK VOID IoInitializeWorkItem(PVOID IoObject, PIO_WORKITEM IoWorkItem) { memset(IoWorkItem, 0, sizeof(HOST_WORK_ITEM)); ((HOST_WORK_ITEM *)IoWorkItem)->DeviceObject = IoObject; }
WEAK VOID IoUninitializeWorkItem(PIO_WORKITEM IoWorkItem) { (void)IoWorkItem; }
WEAK VOID IoQueueWorkItem(PIO_WORKITEM IoWorkItem, PIO_WORKITEM_ROUTINE WorkerRoutine, WORK_QUEUE_TYPE QueueType, PVOID Context)
{
    HOST_WORK_ITEM *Item = (HOST_WORK_ITEM *)IoWorkItem;
    (void)QueueType;
    if (Item->Queued)
        HostFail("work item %p queued twice", (void *)Item);
    Item->Routine = WorkerRoutine;
    Item->RoutineEx = NULL;
    Item->Context = Context;
    Item->Queued = TRUE;
    InsertTailList(&HostWorkQueue, &Item->Link);
}
WEAK VOID IoQueueWorkItemEx(PIO_WORKITEM IoWorkItem, PIO_WORKITEM_ROUTINE_EX WorkerRoutine, WORK_QUEUE_TYPE QueueType, PVOID Context)
{
    IoQueueWorkItem(IoWorkItem, NULL, QueueType, Context);
    ((HOST_WORK_ITEM *)IoWorkItem)->RoutineEx = WorkerRoutine;
}
WEAK VOID ExQueueWorkItem(PWORK_QUEUE_ITEM WorkItem, WORK_QUEUE_TYPE QueueType) { (void)QueueType; InsertTailList(&HostExWorkQueue, &WorkItem->List); }
ULONG HostRunWorkItems(VOID)
{
    ULONG Count = 0;
    while (!IsListEmpty(&HostWorkQueue) || !IsListEmpty(&HostExWorkQueue))
    {
        if (!IsListEmpty(&HostWorkQueue))
        {
            HOST_WORK_ITEM *Item = CONTAINING_RECORD(RemoveHeadList(&HostWorkQueue), HOST_WORK_ITEM, Link);
            Item->Queued = FALSE;
            if (Item->RoutineEx)
                Item->RoutineEx(Item->DeviceObject, Item->Context, (PIO_WORKITEM)Item);
            else
                Item->Routine(Item->DeviceObject, Item->Context);
        }
        else
        {
            PWORK_QUEUE_ITEM Item = CONTAINING_RECORD(RemoveHeadList(&HostExWorkQueue), WORK_QUEUE_ITEM, List);
            Item->WorkerRoutine(Item->Parameter);
        }
        Count++;
    }
    return Count;
}
ULONG HostQueuedWorkItems(VOID)
{
    ULONG Count = 0;
    PLIST_ENTRY Entry;
    for (Entry = HostWorkQueue.Flink; Entry != &HostWorkQueue; Entry = Entry->Flink)
        Count++;
    for (Entry = HostExWorkQueue.Flink; Entry != &HostExWorkQueue; Entry = Entry->Flink)
        Count++;
    return Count;
}

/* IRPs: stack locations follow the packet; dispatch and completion follow the I/O manager's rules */
WEAK VOID IoInitializeIrp(PIRP Irp, USHORT PacketSize, CCHAR StackSize)
{
    memset(Irp, 0, PacketSize);
    Irp->Type = IO_TYPE_IRP;
    Irp->Size = PacketSize;
    Irp->StackCount = StackSize;
    Irp->CurrentLocation = (CHAR)(StackSize + 1);
    InitializeListHead(&Irp->ThreadListEntry);
    Irp->Tail.Overlay.CurrentStackLocation = (PIO_STACK_LOCATION)(Irp + 1) + StackSize;
}
WEAK PIRP IoAllocateIrp(CCHAR StackSize, BOOLEAN ChargeQuota)
{
    USHORT Size = IoSizeOfIrp(StackSize);
    PIRP Irp = ExAllocatePoolWithTag(NonPagedPool, Size, ' prI');
    (void)ChargeQuota;
    if (Irp)
        IoInitializeIrp(Irp, Size, StackSize);
    return Irp;
}
WEAK PIRP IoAllocateIrpEx(PDEVICE_OBJECT DeviceObject, CCHAR StackSize, BOOLEAN ChargeQuota) { (void)DeviceObject; return IoAllocateIrp(StackSize, ChargeQuota); }
WEAK VOID IoFreeIrp(PIRP Irp) { ExFreePool(Irp); }
WEAK VOID IoReuseIrp(PIRP Irp, NTSTATUS Status)
{
    UCHAR AllocationFlags = Irp->AllocationFlags;
    IoInitializeIrp(Irp, Irp->Size, Irp->StackCount);
    Irp->AllocationFlags = AllocationFlags;
    Irp->IoStatus.Status = Status;
}
/* The type of a packet the runtime has completed, until IoInitializeIrp makes a packet of it again */
#define HOST_IRP_COMPLETED ((CSHORT)(IO_TYPE_IRP | 0x4000))
WEAK NTSTATUS IofCallDriver(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    PIO_STACK_LOCATION Stack;
    if (Irp->CurrentLocation <= 1)
        HostFail("IRP %p has no stack location left", (void *)Irp);
    if (Irp->Type == HOST_IRP_COMPLETED)
        HostFail("IRP %p was sent after its completion", (void *)Irp);
    IoSetNextIrpStackLocation(Irp);
    Stack = IoGetCurrentIrpStackLocation(Irp);
    Stack->DeviceObject = DeviceObject;
    return DeviceObject->DriverObject->MajorFunction[Stack->MajorFunction](DeviceObject, Irp);
}
WEAK NTSTATUS PoCallDriver(PDEVICE_OBJECT DeviceObject, PIRP Irp) { return IofCallDriver(DeviceObject, Irp); }
WEAK VOID PoStartNextPowerIrp(PIRP Irp) { (void)Irp; }
ULONG HostCompletedIrps;
WEAK VOID IofCompleteRequest(PIRP Irp, CCHAR PriorityBoost)
{
    PIO_STACK_LOCATION Stack;
    (void)PriorityBoost;
    if (Irp->IoStatus.Status == STATUS_PENDING)
        HostFail("IRP %p completed with STATUS_PENDING", (void *)Irp);
    if (Irp->CancelRoutine)
        HostFail("IRP %p completed with a cancel routine set", (void *)Irp);
    if (Irp->Type == HOST_IRP_COMPLETED || Irp->CurrentLocation > Irp->StackCount + 1)
        HostFail("IRP %p completed twice", (void *)Irp);
    for (Stack = IoGetCurrentIrpStackLocation(Irp); Irp->CurrentLocation <= Irp->StackCount; Stack++)
    {
        Irp->PendingReturned = (Stack->Control & SL_PENDING_RETURNED) != 0;
        Irp->CurrentLocation++;
        Irp->Tail.Overlay.CurrentStackLocation++;
        if (Stack->CompletionRoutine &&
            ((NT_SUCCESS(Irp->IoStatus.Status) && (Stack->Control & SL_INVOKE_ON_SUCCESS)) ||
             (!NT_SUCCESS(Irp->IoStatus.Status) && (Stack->Control & SL_INVOKE_ON_ERROR)) ||
             (Irp->Cancel && (Stack->Control & SL_INVOKE_ON_CANCEL))))
        {
            PDEVICE_OBJECT DeviceObject = Irp->CurrentLocation <= Irp->StackCount ? IoGetCurrentIrpStackLocation(Irp)->DeviceObject : NULL;
            NTSTATUS Status = Stack->CompletionRoutine(DeviceObject, Irp, Stack->Context);
            if (Status == STATUS_MORE_PROCESSING_REQUIRED)
                return;
        }
        else if (Irp->CurrentLocation <= Irp->StackCount && Irp->PendingReturned)
        {
            IoMarkIrpPending(Irp);
        }
    }
    Irp->Type = HOST_IRP_COMPLETED; /* One a completion routine held keeps its type and is completed from where it stopped */
    HostCompletedIrps++;
    if (Irp->UserIosb)
        *Irp->UserIosb = Irp->IoStatus;
    if (Irp->UserEvent)
        KeSetEvent(Irp->UserEvent, PriorityBoost, FALSE);
}
WEAK BOOLEAN IoCancelIrp(PIRP Irp)
{
    KIRQL Irql;
    PDRIVER_CANCEL CancelRoutine;
    IoAcquireCancelSpinLock(&Irql);
    Irp->Cancel = TRUE;
    CancelRoutine = (PDRIVER_CANCEL)__atomic_exchange_n((PVOID volatile *)&Irp->CancelRoutine, NULL, __ATOMIC_SEQ_CST);
    if (CancelRoutine)
    {
        Irp->CancelIrql = Irql;
        CancelRoutine(IoGetCurrentIrpStackLocation(Irp)->DeviceObject, Irp);
        return TRUE;
    }
    IoReleaseCancelSpinLock(Irql);
    return FALSE;
}
WEAK BOOLEAN IoForwardIrpSynchronously(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    NTSTATUS Status;
    IoCopyCurrentIrpStackLocationToNext(Irp);
    Status = IofCallDriver(DeviceObject, Irp);
    if (Status == STATUS_PENDING)
        HostFail("forwarded IRP %p pended", (void *)Irp);
    return TRUE;
}
WEAK NTSTATUS IoSynchronousCallDriver(PDEVICE_OBJECT DeviceObject, PIRP Irp) { NTSTATUS Status = IofCallDriver(DeviceObject, Irp); if (Status == STATUS_PENDING) HostFail("IRP %p pended in a synchronous call", (void *)Irp); return Status; }
WEAK VOID IoStartPacket(PDEVICE_OBJECT DeviceObject, PIRP Irp, PULONG Key, PDRIVER_CANCEL CancelFunction)
{
    BOOLEAN Queued;
    KIRQL Irql;
    IoAcquireCancelSpinLock(&Irql);
    if (CancelFunction)
        (void)__atomic_exchange_n((PVOID volatile *)&Irp->CancelRoutine, (PVOID)CancelFunction, __ATOMIC_SEQ_CST);
    Queued = Key ? KeInsertByKeyDeviceQueue(&DeviceObject->DeviceQueue, &Irp->Tail.Overlay.DeviceQueueEntry, *Key)
                 : KeInsertDeviceQueue(&DeviceObject->DeviceQueue, &Irp->Tail.Overlay.DeviceQueueEntry);
    if (!Queued)
    {
        DeviceObject->CurrentIrp = Irp;
        IoReleaseCancelSpinLock(Irql);
        DeviceObject->DriverObject->DriverStartIo(DeviceObject, Irp);
        return;
    }
    IoReleaseCancelSpinLock(Irql);
}
WEAK VOID IoStartNextPacket(PDEVICE_OBJECT DeviceObject, BOOLEAN Cancelable)
{
    PKDEVICE_QUEUE_ENTRY Entry;
    KIRQL Irql = PASSIVE_LEVEL;
    if (Cancelable)
        IoAcquireCancelSpinLock(&Irql);
    DeviceObject->CurrentIrp = NULL;
    Entry = KeRemoveDeviceQueue(&DeviceObject->DeviceQueue);
    if (Entry)
    {
        PIRP Irp = CONTAINING_RECORD(Entry, IRP, Tail.Overlay.DeviceQueueEntry);
        DeviceObject->CurrentIrp = Irp;
        if (Cancelable)
            IoReleaseCancelSpinLock(Irql);
        DeviceObject->DriverObject->DriverStartIo(DeviceObject, Irp);
        return;
    }
    if (Cancelable)
        IoReleaseCancelSpinLock(Irql);
}
WEAK VOID IoStartNextPacketByKey(PDEVICE_OBJECT DeviceObject, BOOLEAN Cancelable, ULONG Key) { (void)Key; IoStartNextPacket(DeviceObject, Cancelable); }

/* Device objects */
WEAK NTSTATUS IoCreateDevice(PDRIVER_OBJECT DriverObject, ULONG DeviceExtensionSize, PUNICODE_STRING DeviceName, ULONG DeviceType, ULONG DeviceCharacteristics, BOOLEAN Exclusive, PDEVICE_OBJECT *DeviceObject)
{
    PDEVICE_OBJECT Device;
    (void)DeviceName;
    Device = ExAllocatePoolWithTag(NonPagedPool, sizeof(DEVICE_OBJECT) + DeviceExtensionSize, 'veD ');
    if (!Device)
        return STATUS_INSUFFICIENT_RESOURCES;
    memset(Device, 0, sizeof(DEVICE_OBJECT) + DeviceExtensionSize);
    Device->Type = IO_TYPE_DEVICE;
    Device->Size = (USHORT)(sizeof(DEVICE_OBJECT) + DeviceExtensionSize);
    Device->DriverObject = DriverObject;
    Device->DeviceExtension = DeviceExtensionSize ? Device + 1 : NULL;
    Device->DeviceType = DeviceType;
    Device->Characteristics = DeviceCharacteristics;
    Device->Flags = DO_DEVICE_INITIALIZING | (Exclusive ? DO_EXCLUSIVE : 0) | (DeviceName ? DO_DEVICE_HAS_NAME : 0);
    Device->StackSize = 1;
    Device->ReferenceCount = 0;
    KeInitializeDeviceQueue(&Device->DeviceQueue);
    if (DriverObject)
    {
        Device->NextDevice = DriverObject->DeviceObject;
        DriverObject->DeviceObject = Device;
    }
    *DeviceObject = Device;
    return STATUS_SUCCESS;
}
WEAK VOID IoDeleteDevice(PDEVICE_OBJECT DeviceObject)
{
    if (DeviceObject->DriverObject)
    {
        PDEVICE_OBJECT *Link = &DeviceObject->DriverObject->DeviceObject;
        while (*Link && *Link != DeviceObject)
            Link = &(*Link)->NextDevice;
        if (*Link)
            *Link = DeviceObject->NextDevice;
    }
    ExFreePool(DeviceObject);
}
WEAK PDEVICE_OBJECT IoGetAttachedDevice(PDEVICE_OBJECT DeviceObject) { while (DeviceObject->AttachedDevice) DeviceObject = DeviceObject->AttachedDevice; return DeviceObject; }
WEAK PDEVICE_OBJECT IoGetAttachedDeviceReference(PDEVICE_OBJECT DeviceObject) { DeviceObject = IoGetAttachedDevice(DeviceObject); ObfReferenceObject(DeviceObject); return DeviceObject; }
WEAK PDEVICE_OBJECT IoAttachDeviceToDeviceStack(PDEVICE_OBJECT SourceDevice, PDEVICE_OBJECT TargetDevice)
{
    PDEVICE_OBJECT Top = IoGetAttachedDevice(TargetDevice);
    Top->AttachedDevice = SourceDevice;
    SourceDevice->StackSize = (CCHAR)(Top->StackSize + 1);
    return Top;
}
WEAK NTSTATUS IoAttachDeviceToDeviceStackSafe(PDEVICE_OBJECT SourceDevice, PDEVICE_OBJECT TargetDevice, PDEVICE_OBJECT *AttachedTo) { *AttachedTo = IoAttachDeviceToDeviceStack(SourceDevice, TargetDevice); return STATUS_SUCCESS; }
WEAK VOID IoDetachDevice(PDEVICE_OBJECT TargetDevice) { TargetDevice->AttachedDevice = NULL; }

/* Remove locks */
WEAK VOID IoInitializeRemoveLockEx(PIO_REMOVE_LOCK Lock, ULONG AllocateTag, ULONG MaxLockedMinutes, ULONG HighWatermark, ULONG RemlockSize)
{
    (void)AllocateTag;
    (void)MaxLockedMinutes;
    (void)HighWatermark;
    (void)RemlockSize;
    Lock->Common.Removed = FALSE;
    Lock->Common.IoCount = 1;
    KeInitializeEvent(&Lock->Common.RemoveEvent, SynchronizationEvent, FALSE);
}
WEAK NTSTATUS IoAcquireRemoveLockEx(PIO_REMOVE_LOCK Lock, PVOID Tag, PCSTR File, ULONG Line, ULONG RemlockSize)
{
    (void)Tag;
    (void)File;
    (void)Line;
    (void)RemlockSize;
    __atomic_add_fetch(&Lock->Common.IoCount, 1, __ATOMIC_SEQ_CST);
    if (Lock->Common.Removed)
    {
        if (!__atomic_sub_fetch(&Lock->Common.IoCount, 1, __ATOMIC_SEQ_CST))
            KeSetEvent(&Lock->Common.RemoveEvent, 0, FALSE);
        return STATUS_DELETE_PENDING;
    }
    return STATUS_SUCCESS;
}
WEAK VOID IoReleaseRemoveLockEx(PIO_REMOVE_LOCK Lock, PVOID Tag, ULONG RemlockSize)
{
    LONG Count;
    (void)Tag;
    (void)RemlockSize;
    Count = __atomic_sub_fetch(&Lock->Common.IoCount, 1, __ATOMIC_SEQ_CST);
    if (Count < 0)
        HostFail("remove lock %p released below zero", (void *)Lock);
    if (!Count)
        KeSetEvent(&Lock->Common.RemoveEvent, 0, FALSE);
}
WEAK VOID IoReleaseRemoveLockAndWaitEx(PIO_REMOVE_LOCK Lock, PVOID Tag, ULONG RemlockSize)
{
    Lock->Common.Removed = TRUE;
    IoReleaseRemoveLockEx(Lock, Tag, RemlockSize);
    IoReleaseRemoveLockEx(Lock, Tag, RemlockSize);
    KeWaitForSingleObject(&Lock->Common.RemoveEvent, Executive, KernelMode, FALSE, NULL);
}

/* MDLs */
WEAK PMDL IoAllocateMdl(PVOID VirtualAddress, ULONG Length, BOOLEAN SecondaryBuffer, BOOLEAN ChargeQuota, PIRP Irp)
{
    SIZE_T Size = sizeof(MDL) + sizeof(PFN_NUMBER) * ADDRESS_AND_SIZE_TO_SPAN_PAGES(VirtualAddress, Length);
    PMDL Mdl = ExAllocatePoolWithTag(NonPagedPool, Size, ' ldM');
    (void)ChargeQuota;
    if (!Mdl)
        return NULL;
    memset(Mdl, 0, Size);
    MmInitializeMdl(Mdl, VirtualAddress, Length);
    if (Irp)
    {
        if (SecondaryBuffer)
        {
            PMDL Last = Irp->MdlAddress;
            while (Last->Next)
                Last = Last->Next;
            Last->Next = Mdl;
        }
        else
        {
            Irp->MdlAddress = Mdl;
        }
    }
    return Mdl;
}
WEAK VOID IoFreeMdl(PMDL Mdl) { ExFreePool(Mdl); }
WEAK VOID MmBuildMdlForNonPagedPool(PMDL Mdl) { Mdl->MappedSystemVa = MmGetMdlVirtualAddress(Mdl); Mdl->MdlFlags |= MDL_SOURCE_IS_NONPAGED_POOL; }
WEAK VOID MmProbeAndLockPages(PMDL Mdl, KPROCESSOR_MODE AccessMode, LOCK_OPERATION Operation) { (void)AccessMode; (void)Operation; Mdl->MdlFlags |= MDL_PAGES_LOCKED; }
WEAK VOID MmUnlockPages(PMDL Mdl) { Mdl->MdlFlags &= ~MDL_PAGES_LOCKED; }
WEAK PVOID MmMapLockedPagesSpecifyCache(PMDL Mdl, KPROCESSOR_MODE AccessMode, MEMORY_CACHING_TYPE CacheType, PVOID RequestedAddress, ULONG BugCheckOnFailure, ULONG Priority)
{
    (void)AccessMode;
    (void)CacheType;
    (void)RequestedAddress;
    (void)BugCheckOnFailure;
    (void)Priority;
    Mdl->MappedSystemVa = MmGetMdlVirtualAddress(Mdl);
    Mdl->MdlFlags |= MDL_MAPPED_TO_SYSTEM_VA;
    return Mdl->MappedSystemVa;
}
WEAK VOID MmUnmapLockedPages(PVOID BaseAddress, PMDL Mdl) { (void)BaseAddress; Mdl->MdlFlags &= ~MDL_MAPPED_TO_SYSTEM_VA; }

/* Objects carry no header on the host: references are counted globally */
LONG HostObjectReferences;
WEAK LONG_PTR ObfReferenceObject(PVOID Object) { (void)Object; return __atomic_add_fetch(&HostObjectReferences, 1, __ATOMIC_SEQ_CST); }
WEAK LONG_PTR ObfDereferenceObject(PVOID Object) { (void)Object; return __atomic_sub_fetch(&HostObjectReferences, 1, __ATOMIC_SEQ_CST); }
WEAK LONG_PTR ObfReferenceObjectWithTag(PVOID Object, ULONG Tag) { (void)Tag; return ObfReferenceObject(Object); }
WEAK LONG_PTR ObfDereferenceObjectWithTag(PVOID Object, ULONG Tag) { (void)Tag; return ObfDereferenceObject(Object); }
WEAK VOID ObDereferenceObjectDeferDelete(PVOID Object) { ObfDereferenceObject(Object); }
WEAK VOID ObDereferenceObjectDeferDeleteWithTag(PVOID Object, ULONG Tag) { (void)Tag; ObfDereferenceObject(Object); }
WEAK BOOLEAN ObReferenceObjectSafe(PVOID Object) { ObfReferenceObject(Object); return TRUE; }

static _Thread_local ULONG64 HostProcessObject[0x400];
WEAK PEPROCESS IoGetCurrentProcess(VOID) { return (PEPROCESS)HostProcessObject; }
WEAK HANDLE PsGetCurrentProcessId(VOID) { return (HANDLE)(ULONG_PTR)4; }
WEAK HANDLE PsGetCurrentThreadId(VOID) { return (HANDLE)(ULONG_PTR)8; }
WEAK BOOLEAN PsIsSystemThread(PETHREAD Thread) { (void)Thread; return TRUE; }

/* Strings */
WEAK VOID RtlInitUnicodeString(PUNICODE_STRING Destination, PCWSTR Source)
{
    SIZE_T Length = Source ? wcslen(Source) * sizeof(WCHAR) : 0;
    Destination->Buffer = (PWSTR)Source;
    Destination->Length = (USHORT)Length;
    Destination->MaximumLength = Source ? (USHORT)(Length + sizeof(WCHAR)) : 0;
}
WEAK NTSTATUS RtlInitUnicodeStringEx(PUNICODE_STRING Destination, PCWSTR Source)
{
    if (Source && wcslen(Source) * sizeof(WCHAR) > UNICODE_STRING_MAX_BYTES - sizeof(WCHAR))
        return STATUS_NAME_TOO_LONG;
    RtlInitUnicodeString(Destination, Source);
    return STATUS_SUCCESS;
}
WEAK VOID RtlInitAnsiString(PANSI_STRING Destination, PCSZ Source)
{
    SIZE_T Length = Source ? strlen(Source) : 0;
    Destination->Buffer = (PCHAR)Source;
    Destination->Length = (USHORT)Length;
    Destination->MaximumLength = Source ? (USHORT)(Length + 1) : 0;
}
WEAK NTSTATUS RtlInitAnsiStringEx(PANSI_STRING Destination, PCSZ Source) { RtlInitAnsiString(Destination, Source); return STATUS_SUCCESS; }
WEAK VOID RtlInitString(PSTRING Destination, PCSZ Source) { RtlInitAnsiString(Destination, Source); }
WEAK VOID RtlCopyUnicodeString(PUNICODE_STRING Destination, PCUNICODE_STRING Source)
{
    USHORT Length;
    if (!Source)
    {
        Destination->Length = 0;
        return;
    }
    Length = min(Source->Length, Destination->MaximumLength);
    memmove(Destination->Buffer, Source->Buffer, Length);
    Destination->Length = Length;
    if (Length + sizeof(WCHAR) <= Destination->MaximumLength)
        Destination->Buffer[Length / sizeof(WCHAR)] = 0;
}
WEAK VOID RtlCopyString(PSTRING Destination, const STRING *Source)
{
    USHORT Length;
    if (!Source)
    {
        Destination->Length = 0;
        return;
    }
    Length = min(Source->Length, Destination->MaximumLength);
    memmove(Destination->Buffer, Source->Buffer, Length);
    Destination->Length = Length;
}
WEAK NTSTATUS RtlAppendUnicodeStringToString(PUNICODE_STRING Destination, PCUNICODE_STRING Source)
{
    if (!Source->Length)
        return STATUS_SUCCESS;
    if (Destination->Length + Source->Length > Destination->MaximumLength)
        return STATUS_BUFFER_TOO_SMALL;
    memmove((PCHAR)Destination->Buffer + Destination->Length, Source->Buffer, Source->Length);
    Destination->Length += Source->Length;
    if (Destination->Length + sizeof(WCHAR) <= Destination->MaximumLength)
        Destination->Buffer[Destination->Length / sizeof(WCHAR)] = 0;
    return STATUS_SUCCESS;
}
WEAK NTSTATUS RtlAppendUnicodeToString(PUNICODE_STRING Destination, PCWSTR Source)
{
    UNICODE_STRING String;
    RtlInitUnicodeString(&String, Source);
    return RtlAppendUnicodeStringToString(Destination, &String);
}
WEAK NTSTATUS RtlAppendStringToString(PSTRING Destination, const STRING *Source)
{
    if (Destination->Length + Source->Length > Destination->MaximumLength)
        return STATUS_BUFFER_TOO_SMALL;
    memmove(Destination->Buffer + Destination->Length, Source->Buffer, Source->Length);
    Destination->Length += Source->Length;
    return STATUS_SUCCESS;
}
WEAK WCHAR RtlUpcaseUnicodeChar(WCHAR c) { return HostUpcase(c); }
WEAK WCHAR RtlDowncaseUnicodeChar(WCHAR c) { return HostDowncase(c); }
WEAK CHAR RtlUpperChar(CHAR c) { return (CHAR)((c >= 'a' && c <= 'z') ? c - 'a' + 'A' : c); }
WEAK LONG RtlCompareUnicodeString(PCUNICODE_STRING s1, PCUNICODE_STRING s2, BOOLEAN CaseInSensitive)
{
    USHORT i, n = min(s1->Length, s2->Length) / sizeof(WCHAR);
    for (i = 0; i < n; i++)
    {
        WCHAR a = s1->Buffer[i], b = s2->Buffer[i];
        if (CaseInSensitive)
        {
            a = HostUpcase(a);
            b = HostUpcase(b);
        }
        if (a != b)
            return (LONG)a - (LONG)b;
    }
    return (LONG)s1->Length - (LONG)s2->Length;
}
WEAK BOOLEAN RtlEqualUnicodeString(PCUNICODE_STRING s1, PCUNICODE_STRING s2, BOOLEAN CaseInSensitive) { return s1->Length == s2->Length && !RtlCompareUnicodeString(s1, s2, CaseInSensitive); }
WEAK BOOLEAN RtlPrefixUnicodeString(PCUNICODE_STRING s1, PCUNICODE_STRING s2, BOOLEAN CaseInSensitive)
{
    UNICODE_STRING Head;
    if (s1->Length > s2->Length)
        return FALSE;
    Head = *s2;
    Head.Length = s1->Length;
    return !RtlCompareUnicodeString(s1, &Head, CaseInSensitive);
}
WEAK LONG RtlCompareString(const STRING *s1, const STRING *s2, BOOLEAN CaseInSensitive)
{
    USHORT i, n = min(s1->Length, s2->Length);
    for (i = 0; i < n; i++)
    {
        CHAR a = s1->Buffer[i], b = s2->Buffer[i];
        if (CaseInSensitive)
        {
            a = RtlUpperChar(a);
            b = RtlUpperChar(b);
        }
        if (a != b)
            return (LONG)(UCHAR)a - (LONG)(UCHAR)b;
    }
    return (LONG)s1->Length - (LONG)s2->Length;
}
WEAK BOOLEAN RtlPrefixString(const STRING *s1, const STRING *s2, BOOLEAN CaseInSensitive)
{
    STRING Head = *s2;

    if (s1->Length > s2->Length)
        return FALSE;
    Head.Length = s1->Length;
    return !RtlCompareString(s1, &Head, CaseInSensitive);
}
WEAK BOOLEAN RtlEqualString(const STRING *s1, const STRING *s2, BOOLEAN CaseInSensitive) { return s1->Length == s2->Length && !RtlCompareString(s1, s2, CaseInSensitive); }
WEAK NTSTATUS RtlUpcaseUnicodeString(PUNICODE_STRING Destination, PCUNICODE_STRING Source, BOOLEAN Allocate)
{
    USHORT i;
    if (Allocate)
    {
        Destination->Buffer = ExAllocatePoolWithTag(PagedPool, Source->Length + sizeof(WCHAR), 'rtsU');
        if (!Destination->Buffer)
            return STATUS_NO_MEMORY;
        Destination->MaximumLength = Source->Length + sizeof(WCHAR);
    }
    else if (Source->Length > Destination->MaximumLength)
    {
        return STATUS_BUFFER_OVERFLOW;
    }
    for (i = 0; i < Source->Length / sizeof(WCHAR); i++)
        Destination->Buffer[i] = HostUpcase(Source->Buffer[i]);
    Destination->Length = Source->Length;
    return STATUS_SUCCESS;
}
WEAK NTSTATUS RtlDowncaseUnicodeString(PUNICODE_STRING Destination, PCUNICODE_STRING Source, BOOLEAN Allocate)
{
    USHORT i;
    NTSTATUS Status = RtlUpcaseUnicodeString(Destination, Source, Allocate);
    if (NT_SUCCESS(Status))
        for (i = 0; i < Source->Length / sizeof(WCHAR); i++)
            Destination->Buffer[i] = HostDowncase(Source->Buffer[i]);
    return Status;
}
WEAK NTSTATUS RtlAnsiStringToUnicodeString(PUNICODE_STRING Destination, PCANSI_STRING Source, BOOLEAN Allocate)
{
    USHORT i, Length = (USHORT)(Source->Length * sizeof(WCHAR));
    if (Allocate)
    {
        Destination->Buffer = ExAllocatePoolWithTag(PagedPool, Length + sizeof(WCHAR), 'rtsU');
        if (!Destination->Buffer)
            return STATUS_NO_MEMORY;
        Destination->MaximumLength = Length + sizeof(WCHAR);
    }
    else if (Length > Destination->MaximumLength)
    {
        return STATUS_BUFFER_OVERFLOW;
    }
    for (i = 0; i < Source->Length; i++)
        Destination->Buffer[i] = (UCHAR)Source->Buffer[i];
    Destination->Length = Length;
    if (Length + sizeof(WCHAR) <= Destination->MaximumLength)
        Destination->Buffer[i] = 0;
    return STATUS_SUCCESS;
}
WEAK NTSTATUS RtlUnicodeStringToAnsiString(PANSI_STRING Destination, PCUNICODE_STRING Source, BOOLEAN Allocate)
{
    USHORT i, Length = Source->Length / sizeof(WCHAR);
    if (Allocate)
    {
        Destination->Buffer = ExAllocatePoolWithTag(PagedPool, Length + 1u, 'rtsA');
        if (!Destination->Buffer)
            return STATUS_NO_MEMORY;
        Destination->MaximumLength = Length + 1;
    }
    else if (Length >= Destination->MaximumLength)
    {
        return STATUS_BUFFER_OVERFLOW;
    }
    for (i = 0; i < Length; i++)
        Destination->Buffer[i] = Source->Buffer[i] < 0x80 ? (CHAR)Source->Buffer[i] : '?';
    Destination->Buffer[i] = 0;
    Destination->Length = Length;
    return STATUS_SUCCESS;
}
WEAK NTSTATUS RtlOemStringToUnicodeString(PUNICODE_STRING Destination, PCOEM_STRING Source, BOOLEAN Allocate) { return RtlAnsiStringToUnicodeString(Destination, (PCANSI_STRING)Source, Allocate); }
WEAK NTSTATUS RtlUnicodeStringToOemString(POEM_STRING Destination, PCUNICODE_STRING Source, BOOLEAN Allocate) { return RtlUnicodeStringToAnsiString(Destination, Source, Allocate); }
WEAK VOID RtlFreeUnicodeString(PUNICODE_STRING String) { if (String->Buffer) ExFreePool(String->Buffer); String->Buffer = NULL; String->Length = String->MaximumLength = 0; }
WEAK VOID RtlFreeAnsiString(PANSI_STRING String) { if (String->Buffer) ExFreePool(String->Buffer); String->Buffer = NULL; String->Length = String->MaximumLength = 0; }
WEAK VOID RtlFreeOemString(POEM_STRING String) { RtlFreeAnsiString(String); }
WEAK BOOLEAN RtlCreateUnicodeString(PUNICODE_STRING Destination, PCWSTR Source)
{
    SIZE_T Size = (wcslen(Source) + 1) * sizeof(WCHAR);
    Destination->Buffer = ExAllocatePoolWithTag(PagedPool, Size, 'rtsU');
    if (!Destination->Buffer)
        return FALSE;
    memcpy(Destination->Buffer, Source, Size);
    Destination->MaximumLength = (USHORT)Size;
    Destination->Length = (USHORT)(Size - sizeof(WCHAR));
    return TRUE;
}
WEAK NTSTATUS RtlDuplicateUnicodeString(ULONG Flags, PCUNICODE_STRING In, PUNICODE_STRING Out)
{
    USHORT Size = (USHORT)(In->Length + ((Flags & 1) ? sizeof(WCHAR) : 0));
    Out->Buffer = Size ? ExAllocatePoolWithTag(PagedPool, Size, 'rtsU') : NULL;
    if (Size && !Out->Buffer)
        return STATUS_NO_MEMORY;
    if (In->Length)
        memcpy(Out->Buffer, In->Buffer, In->Length);
    if (Flags & 1)
        Out->Buffer[In->Length / sizeof(WCHAR)] = 0;
    Out->Length = In->Length;
    Out->MaximumLength = Size;
    return STATUS_SUCCESS;
}
WEAK NTSTATUS RtlUnicodeStringToInteger(PCUNICODE_STRING String, ULONG Base, PULONG Value)
{
    USHORT i = 0, n = String->Length / sizeof(WCHAR);
    ULONG Result = 0;
    BOOLEAN Negative = FALSE;
    while (i < n && String->Buffer[i] <= ' ')
        i++;
    if (i < n && (String->Buffer[i] == '-' || String->Buffer[i] == '+'))
        Negative = String->Buffer[i++] == '-';
    if (!Base)
    {
        Base = 10;
        if (i + 1 < n && String->Buffer[i] == '0')
        {
            WCHAR p = String->Buffer[i + 1];
            if (p == 'x' || p == 'X') { Base = 16; i += 2; }
            else if (p == 'o' || p == 'O') { Base = 8; i += 2; }
            else if (p == 'b' || p == 'B') { Base = 2; i += 2; }
        }
    }
    else if (Base != 2 && Base != 8 && Base != 10 && Base != 16)
    {
        return STATUS_INVALID_PARAMETER;
    }
    for (; i < n; i++)
    {
        WCHAR c = String->Buffer[i];
        ULONG Digit = (c >= '0' && c <= '9') ? (ULONG)(c - '0') : (c >= 'a' && c <= 'f') ? (ULONG)(c - 'a' + 10) : (c >= 'A' && c <= 'F') ? (ULONG)(c - 'A' + 10) : 99;
        if (Digit >= Base)
            break;
        Result = Result * Base + Digit;
    }
    *Value = Negative ? (ULONG)-(LONG)Result : Result;
    return STATUS_SUCCESS;
}
WEAK NTSTATUS RtlCharToInteger(PCSZ String, ULONG Base, PULONG Value)
{
    ANSI_STRING Ansi;
    UNICODE_STRING Unicode;
    WCHAR Buffer[64];
    RtlInitAnsiString(&Ansi, String);
    RtlInitEmptyUnicodeString(&Unicode, Buffer, sizeof(Buffer));
    if (!NT_SUCCESS(RtlAnsiStringToUnicodeString(&Unicode, &Ansi, FALSE)))
        return STATUS_INVALID_PARAMETER;
    return RtlUnicodeStringToInteger(&Unicode, Base, Value);
}
WEAK NTSTATUS RtlIntegerToChar(ULONG Value, ULONG Base, ULONG Length, PCHAR String)
{
    CHAR Buffer[33];
    int n;
    if (!Base)
        Base = 10;
    if (Base == 16)
        n = snprintf(Buffer, sizeof(Buffer), "%X", Value);
    else if (Base == 8)
        n = snprintf(Buffer, sizeof(Buffer), "%o", Value);
    else if (Base == 10)
        n = snprintf(Buffer, sizeof(Buffer), "%u", Value);
    else if (Base == 2)
    {
        int i;
        n = 0;
        for (i = 31; i >= 0; i--)
            if (n || (Value >> i) & 1 || i == 0)
                Buffer[n++] = (CHAR)('0' + ((Value >> i) & 1));
        Buffer[n] = 0;
    }
    else
        return STATUS_INVALID_PARAMETER;
    if ((ULONG)n > Length)
        return STATUS_BUFFER_OVERFLOW;
    memcpy(String, Buffer, (ULONG)n < Length ? (size_t)n + 1 : (size_t)n);
    return STATUS_SUCCESS;
}
WEAK NTSTATUS RtlIntegerToUnicodeString(ULONG Value, ULONG Base, PUNICODE_STRING String)
{
    CHAR Buffer[33];
    ANSI_STRING Ansi;
    NTSTATUS Status = RtlIntegerToChar(Value, Base, sizeof(Buffer), Buffer);
    if (!NT_SUCCESS(Status))
        return Status;
    RtlInitAnsiString(&Ansi, Buffer);
    return RtlAnsiStringToUnicodeString(String, &Ansi, FALSE);
}
WEAK SIZE_T RtlCompareMemory(const VOID *Source1, const VOID *Source2, SIZE_T Length)
{
    SIZE_T i;
    for (i = 0; i < Length && ((const UCHAR *)Source1)[i] == ((const UCHAR *)Source2)[i]; i++)
        ;
    return i;
}
WEAK SIZE_T RtlCompareMemoryUlong(PVOID Source, SIZE_T Length, ULONG Pattern)
{
    SIZE_T i;
    for (i = 0; i + sizeof(ULONG) <= Length && ((PULONG)Source)[i / sizeof(ULONG)] == Pattern; i += sizeof(ULONG))
        ;
    return i;
}
WEAK NTSTATUS RtlStringFromGUID(REFGUID Guid, PUNICODE_STRING GuidString)
{
    CHAR Buffer[40];
    ANSI_STRING Ansi;
    snprintf(Buffer, sizeof(Buffer), "{%08X-%04X-%04X-%02X%02X-%02X%02X%02X%02X%02X%02X}", Guid->Data1, Guid->Data2, Guid->Data3,
             Guid->Data4[0], Guid->Data4[1], Guid->Data4[2], Guid->Data4[3], Guid->Data4[4], Guid->Data4[5], Guid->Data4[6], Guid->Data4[7]);
    RtlInitAnsiString(&Ansi, Buffer);
    return RtlAnsiStringToUnicodeString(GuidString, &Ansi, TRUE);
}

/* Bitmaps */
WEAK VOID RtlInitializeBitMap(PRTL_BITMAP BitMap, PULONG Buffer, ULONG Size) { BitMap->SizeOfBitMap = Size; BitMap->Buffer = Buffer; }
WEAK VOID RtlClearAllBits(PRTL_BITMAP BitMap) { memset(BitMap->Buffer, 0, ((BitMap->SizeOfBitMap + 31) / 32) * sizeof(ULONG)); }
WEAK VOID RtlSetAllBits(PRTL_BITMAP BitMap) { memset(BitMap->Buffer, 0xff, ((BitMap->SizeOfBitMap + 31) / 32) * sizeof(ULONG)); }
WEAK BOOLEAN RtlTestBit(PRTL_BITMAP BitMap, ULONG Bit) { return (BOOLEAN)((BitMap->Buffer[Bit / 32] >> (Bit % 32)) & 1); }
WEAK VOID RtlSetBit(PRTL_BITMAP BitMap, ULONG Bit) { BitMap->Buffer[Bit / 32] |= 1U << (Bit % 32); }
WEAK VOID RtlClearBit(PRTL_BITMAP BitMap, ULONG Bit) { BitMap->Buffer[Bit / 32] &= ~(1U << (Bit % 32)); }
WEAK VOID RtlSetBits(PRTL_BITMAP BitMap, ULONG Start, ULONG Count) { ULONG i; for (i = Start; i < Start + Count; i++) RtlSetBit(BitMap, i); }
WEAK VOID RtlClearBits(PRTL_BITMAP BitMap, ULONG Start, ULONG Count) { ULONG i; for (i = Start; i < Start + Count; i++) RtlClearBit(BitMap, i); }
WEAK BOOLEAN RtlAreBitsClear(PRTL_BITMAP BitMap, ULONG Start, ULONG Length) { ULONG i; if (Start + Length > BitMap->SizeOfBitMap) return FALSE; for (i = Start; i < Start + Length; i++) if (RtlTestBit(BitMap, i)) return FALSE; return TRUE; }
WEAK BOOLEAN RtlAreBitsSet(PRTL_BITMAP BitMap, ULONG Start, ULONG Length) { ULONG i; if (Start + Length > BitMap->SizeOfBitMap) return FALSE; for (i = Start; i < Start + Length; i++) if (!RtlTestBit(BitMap, i)) return FALSE; return TRUE; }
WEAK ULONG RtlNumberOfSetBits(PRTL_BITMAP BitMap) { ULONG i, n = 0; for (i = 0; i < BitMap->SizeOfBitMap; i++) n += RtlTestBit(BitMap, i); return n; }
WEAK ULONG RtlNumberOfClearBits(PRTL_BITMAP BitMap) { return BitMap->SizeOfBitMap - RtlNumberOfSetBits(BitMap); }
static ULONG HostFindBits(PRTL_BITMAP BitMap, ULONG Count, ULONG Hint, BOOLEAN Set)
{
    ULONG Pass, i, Run;
    if (!Count || Count > BitMap->SizeOfBitMap)
        return Count ? MAXULONG : 0;
    if (Hint >= BitMap->SizeOfBitMap)
        Hint = 0;
    for (Pass = 0; Pass < 2; Pass++)
    {
        ULONG From = Pass ? 0 : Hint;
        for (i = From, Run = 0; i < BitMap->SizeOfBitMap; i++)
        {
            Run = RtlTestBit(BitMap, i) == Set ? Run + 1 : 0;
            if (Run == Count)
                return i + 1 - Count;
        }
    }
    return MAXULONG;
}
WEAK ULONG RtlFindClearBits(PRTL_BITMAP BitMap, ULONG Count, ULONG Hint) { return HostFindBits(BitMap, Count, Hint, FALSE); }
WEAK ULONG RtlFindSetBits(PRTL_BITMAP BitMap, ULONG Count, ULONG Hint) { return HostFindBits(BitMap, Count, Hint, TRUE); }
WEAK ULONG RtlFindClearBitsAndSet(PRTL_BITMAP BitMap, ULONG Count, ULONG Hint) { ULONG i = RtlFindClearBits(BitMap, Count, Hint); if (i != MAXULONG) RtlSetBits(BitMap, i, Count); return i; }
WEAK ULONG RtlFindSetBitsAndClear(PRTL_BITMAP BitMap, ULONG Count, ULONG Hint) { ULONG i = RtlFindSetBits(BitMap, Count, Hint); if (i != MAXULONG) RtlClearBits(BitMap, i, Count); return i; }
WEAK CCHAR RtlFindLeastSignificantBit(ULONGLONG Set) { return Set ? (CCHAR)__builtin_ctzll(Set) : -1; }
WEAK CCHAR RtlFindMostSignificantBit(ULONGLONG Set) { return Set ? (CCHAR)(63 - __builtin_clzll(Set)) : -1; }

/* Safe integer arithmetic */
WEAK NTSTATUS RtlULongAdd(ULONG a, ULONG b, PULONG r) { if (__builtin_add_overflow(a, b, r)) { *r = MAXULONG; return STATUS_INTEGER_OVERFLOW; } return STATUS_SUCCESS; }
WEAK NTSTATUS RtlULongMult(ULONG a, ULONG b, PULONG r) { if (__builtin_mul_overflow(a, b, r)) { *r = MAXULONG; return STATUS_INTEGER_OVERFLOW; } return STATUS_SUCCESS; }
WEAK NTSTATUS RtlULongSub(ULONG a, ULONG b, PULONG r) { if (__builtin_sub_overflow(a, b, r)) { *r = MAXULONG; return STATUS_INTEGER_OVERFLOW; } return STATUS_SUCCESS; }
WEAK NTSTATUS RtlSizeTAdd(SIZE_T a, SIZE_T b, PSIZE_T r) { if (__builtin_add_overflow(a, b, r)) { *r = MAXSIZE_T; return STATUS_INTEGER_OVERFLOW; } return STATUS_SUCCESS; }
WEAK NTSTATUS RtlSizeTMult(SIZE_T a, SIZE_T b, PSIZE_T r) { if (__builtin_mul_overflow(a, b, r)) { *r = MAXSIZE_T; return STATUS_INTEGER_OVERFLOW; } return STATUS_SUCCESS; }
WEAK NTSTATUS RtlSizeTSub(SIZE_T a, SIZE_T b, PSIZE_T r) { if (__builtin_sub_overflow(a, b, r)) { *r = MAXSIZE_T; return STATUS_INTEGER_OVERFLOW; } return STATUS_SUCCESS; }
WEAK NTSTATUS RtlULongLongAdd(ULONGLONG a, ULONGLONG b, PULONGLONG r) { if (__builtin_add_overflow(a, b, r)) { *r = MAXULONGLONG; return STATUS_INTEGER_OVERFLOW; } return STATUS_SUCCESS; }
WEAK NTSTATUS RtlULongLongMult(ULONGLONG a, ULONGLONG b, PULONGLONG r) { if (__builtin_mul_overflow(a, b, r)) { *r = MAXULONGLONG; return STATUS_INTEGER_OVERFLOW; } return STATUS_SUCCESS; }
WEAK NTSTATUS RtlUShortAdd(USHORT a, USHORT b, PUSHORT r) { if (__builtin_add_overflow(a, b, r)) { *r = MAXUSHORT; return STATUS_INTEGER_OVERFLOW; } return STATUS_SUCCESS; }
WEAK NTSTATUS RtlULongLongToULong(ULONGLONG a, PULONG r) { if (a > MAXULONG) { *r = MAXULONG; return STATUS_INTEGER_OVERFLOW; } *r = (ULONG)a; return STATUS_SUCCESS; }
WEAK NTSTATUS RtlSizeTToULong(SIZE_T a, PULONG r) { if (a > MAXULONG) { *r = MAXULONG; return STATUS_INTEGER_OVERFLOW; } *r = (ULONG)a; return STATUS_SUCCESS; }
WEAK NTSTATUS RtlULongToUShort(ULONG a, PUSHORT r) { if (a > MAXUSHORT) { *r = MAXUSHORT; return STATUS_INTEGER_OVERFLOW; } *r = (USHORT)a; return STATUS_SUCCESS; }
WEAK NTSTATUS RtlULongPtrAdd(ULONG_PTR a, ULONG_PTR b, PULONG_PTR r) { if (__builtin_add_overflow(a, b, r)) { *r = MAXULONG_PTR; return STATUS_INTEGER_OVERFLOW; } return STATUS_SUCCESS; }
WEAK NTSTATUS RtlULongPtrMult(ULONG_PTR a, ULONG_PTR b, PULONG_PTR r) { if (__builtin_mul_overflow(a, b, r)) { *r = MAXULONG_PTR; return STATUS_INTEGER_OVERFLOW; } return STATUS_SUCCESS; }

/* Port I/O: a test that drives a device replaces these */

/* Wide strings with a 16-bit wchar_t */
size_t wcslen(const WCHAR *s) { size_t n = 0; while (s[n]) n++; return n; }
static WCHAR HostUpcase(WCHAR c) { return (WCHAR)((c >= 'a' && c <= 'z') ? c - 'a' + 'A' : c); }
static WCHAR HostDowncase(WCHAR c) { return (WCHAR)((c >= 'A' && c <= 'Z') ? c - 'A' + 'a' : c); }
int wcscmp(const WCHAR *a, const WCHAR *b) { while (*a && *a == *b) { a++; b++; } return (int)*a - (int)*b; }
int wcsncmp(const WCHAR *a, const WCHAR *b, size_t n) { for (; n; n--, a++, b++) { if (*a != *b || !*a) return (int)*a - (int)*b; } return 0; }
int _wcsicmp(const WCHAR *a, const WCHAR *b) { while (*a && HostUpcase(*a) == HostUpcase(*b)) { a++; b++; } return (int)HostUpcase(*a) - (int)HostUpcase(*b); }
int _wcsnicmp(const WCHAR *a, const WCHAR *b, size_t n) { for (; n; n--, a++, b++) { WCHAR x = HostUpcase(*a), y = HostUpcase(*b); if (x != y || !x) return (int)x - (int)y; } return 0; }
WCHAR *wcscpy(WCHAR *d, const WCHAR *s) { WCHAR *r = d; do { *d++ = *s; } while (*s++); return r; }
WCHAR *wcsncpy(WCHAR *d, const WCHAR *s, size_t n) { size_t i; for (i = 0; i < n && s[i]; i++) d[i] = s[i]; for (; i < n; i++) d[i] = 0; return d; }
WCHAR *wcscat(WCHAR *d, const WCHAR *s) { wcscpy(d + wcslen(d), s); return d; }
WCHAR *wcschr(const WCHAR *s, WCHAR c) { for (;; s++) { if (*s == c) return (WCHAR *)s; if (!*s) return NULL; } }
WCHAR *wcsrchr(const WCHAR *s, WCHAR c) { const WCHAR *r = NULL; for (;; s++) { if (*s == c) r = s; if (!*s) return (WCHAR *)r; } }
WCHAR *wcsstr(const WCHAR *s, const WCHAR *n) { size_t l = wcslen(n); if (!l) return (WCHAR *)s; for (; *s; s++) if (!wcsncmp(s, n, l)) return (WCHAR *)s; return NULL; }
int _vsnwprintf(WCHAR *Buffer, size_t Count, const WCHAR *Format, va_list Arguments)
{
    /* A result that fills the buffer has no terminator. Windows rules: %s, %c and %ws take wide arguments, %S and %hs narrow ones, %wZ a UNICODE_STRING, %Z an ANSI_STRING */
    size_t Out = 0;
    char Spec[32], Text[128];
#define HOST_PUT(c) do { WCHAR HostPutChar = (WCHAR)(c); if (Out < Count) Buffer[Out] = HostPutChar; Out++; } while (0)
    while (*Format)
    {
        size_t s = 0;
        int Wide = 1, Long = 0, Width = -1, Precision = -1, Left = 0;
        if (*Format != '%')
        {
            HOST_PUT(*Format++);
            continue;
        }
        Spec[s++] = (char)*Format++;
        while (*Format == '-' || *Format == '+' || *Format == ' ' || *Format == '#' || *Format == '0')
        {
            if (*Format == '-')
                Left = 1;
            Spec[s++] = (char)*Format++;
        }
        if (*Format == '*')
        {
            Width = va_arg(Arguments, int);
            s += (size_t)snprintf(Spec + s, sizeof(Spec) - s, "%d", Width);
            Format++;
        }
        else
        {
            if (*Format >= '0' && *Format <= '9')
                Width = 0;
            while (*Format >= '0' && *Format <= '9')
            {
                Width = Width * 10 + (*Format - '0');
                Spec[s++] = (char)*Format++;
            }
        }
        if (*Format == '.')
        {
            Spec[s++] = (char)*Format++;
            Precision = 0;
            if (*Format == '*')
            {
                Precision = va_arg(Arguments, int);
                s += (size_t)snprintf(Spec + s, sizeof(Spec) - s, "%d", Precision);
                Format++;
            }
            while (*Format >= '0' && *Format <= '9')
            {
                Precision = Precision * 10 + (*Format - '0');
                Spec[s++] = (char)*Format++;
            }
        }
        for (;;)
        {
            if (*Format == 'h') { Wide = 0; Format++; }
            else if (*Format == 'w') { Wide = 2; Format++; }
            else if (*Format == 'l') { Long++; Format++; }
            else if (*Format == 'z' || *Format == 'I') { Long = 2; Format++; if (Format[0] == '6' && Format[1] == '4') Format += 2; else if (Format[0] == '3' && Format[1] == '2') { Long = 0; Format += 2; } }
            else break;
        }
        switch (*Format)
        {
            case '%':
                HOST_PUT('%');
                break;
            case 'c':
            case 'C':
            {
                int c = va_arg(Arguments, int);
                int Pad = Width > 1 ? Width - 1 : 0;
                if (!Left) while (Pad-- > 0) HOST_PUT(' ');
                HOST_PUT(*Format == 'C' && Wide == 1 ? (UCHAR)c : (WCHAR)c);
                if (Left) while (Pad-- > 0) HOST_PUT(' ');
                break;
            }
            case 's':
            case 'S':
            case 'Z':
            {
                const WCHAR *W = NULL;
                const char *A = NULL;
                size_t Length, i;
                int Pad;
                if (*Format == 'Z')
                {
                    if (Wide == 2)
                    {
                        PCUNICODE_STRING u = va_arg(Arguments, PCUNICODE_STRING);
                        W = u && u->Buffer ? u->Buffer : L"(null)";
                        Length = u && u->Buffer ? u->Length / sizeof(WCHAR) : 6;
                    }
                    else
                    {
                        PCANSI_STRING a = va_arg(Arguments, PCANSI_STRING);
                        A = a && a->Buffer ? a->Buffer : "(null)";
                        Length = a && a->Buffer ? a->Length : 6;
                    }
                }
                else if ((*Format == 's' && Wide) || (*Format == 'S' && Wide == 2))
                {
                    W = va_arg(Arguments, const WCHAR *);
                    if (!W)
                        W = L"(null)";
                    Length = wcslen(W);
                }
                else
                {
                    A = va_arg(Arguments, const char *);
                    if (!A)
                        A = "(null)";
                    Length = strlen(A);
                }
                if (Precision >= 0 && (size_t)Precision < Length)
                    Length = (size_t)Precision;
                Pad = Width > (int)Length ? Width - (int)Length : 0;
                if (!Left) while (Pad-- > 0) HOST_PUT(' ');
                for (i = 0; i < Length; i++)
                    HOST_PUT(W ? W[i] : (UCHAR)A[i]);
                if (Left) while (Pad-- > 0) HOST_PUT(' ');
                break;
            }
            case 'd': case 'i': case 'u': case 'x': case 'X': case 'o': case 'p':
            {
                size_t i;
                int n;
                if (*Format == 'p')
                {
                    Spec[s++] = 'p';
                    Spec[s] = 0;
                    n = snprintf(Text, sizeof(Text), Spec, va_arg(Arguments, void *));
                }
                else
                {
                    Spec[s++] = 'l';
                    Spec[s++] = 'l';
                    Spec[s++] = (char)*Format;
                    Spec[s] = 0;
                    if (*Format == 'd' || *Format == 'i')
                        n = snprintf(Text, sizeof(Text), Spec, Long >= 2 ? va_arg(Arguments, long long) : (long long)va_arg(Arguments, int));
                    else
                        n = snprintf(Text, sizeof(Text), Spec, Long >= 2 ? va_arg(Arguments, unsigned long long) : (unsigned long long)va_arg(Arguments, unsigned int));
                }
                for (i = 0; n > 0 && i < (size_t)n; i++)
                    HOST_PUT(Text[i]);
                break;
            }
            default:
                HostFail("_vsnwprintf: unsupported conversion %c", (char)*Format);
        }
        if (*Format)
            Format++;
    }
    if (Out < Count)
        Buffer[Out] = 0;
    return Out <= Count ? (int)Out : -1;
#undef HOST_PUT
}
int _snwprintf(WCHAR *Buffer, size_t Count, const WCHAR *Format, ...) { va_list ap; int n; va_start(ap, Format); n = _vsnwprintf(Buffer, Count, Format, ap); va_end(ap); return n; }
int _swprintf(WCHAR *Buffer, const WCHAR *Format, ...) { va_list ap; int n; va_start(ap, Format); n = _vsnwprintf(Buffer, 0x10000, Format, ap); va_end(ap); return n; }
/* The other wide functions of the C library: the host's own link, but read 32-bit characters.
   Hidden, because the macOS loader prefers the C library to a weak definition it can see */
#define HOST_WIDE __attribute__((weak, visibility("hidden")))
static size_t HostSpan(const WCHAR *Text, const WCHAR *Set, BOOLEAN Member)
{
    size_t Length;
    for (Length = 0; Text[Length] && (wcschr(Set, Text[Length]) != NULL) == Member; Length++)
        ;
    return Length;
}
HOST_WIDE size_t wcsspn(const WCHAR *Text, const WCHAR *Set) { return HostSpan(Text, Set, TRUE); }
HOST_WIDE size_t wcscspn(const WCHAR *Text, const WCHAR *Set) { return HostSpan(Text, Set, FALSE); }
HOST_WIDE WCHAR *wcspbrk(const WCHAR *Text, const WCHAR *Set) { Text += HostSpan(Text, Set, FALSE); return *Text ? (WCHAR *)Text : NULL; }
HOST_WIDE WCHAR *
wcstok(WCHAR *Text, const WCHAR *Set, WCHAR **Next)
{
    WCHAR *Token = Text ? Text : *Next;

    if (!Token)
        return NULL;
    Token += HostSpan(Token, Set, TRUE);
    *Next = Token + HostSpan(Token, Set, FALSE);
    if (**Next)
        *(*Next)++ = UNICODE_NULL;
    return *Token ? Token : NULL;
}
HOST_WIDE size_t wcsnlen(const WCHAR *Text, size_t Count) { size_t n = 0; while (n < Count && Text[n]) n++; return n; }
HOST_WIDE WCHAR *wcsncat(WCHAR *d, const WCHAR *s, size_t n) { WCHAR *e = d + wcslen(d); while (n-- && *s) *e++ = *s++; *e = 0; return d; }
HOST_WIDE WCHAR *wcsdup(const WCHAR *Text) { size_t Size = (wcslen(Text) + 1) * sizeof(WCHAR); WCHAR *Copy = malloc(Size); return Copy ? memcpy(Copy, Text, Size) : NULL; }
HOST_WIDE int wcscoll(const WCHAR *a, const WCHAR *b) { return wcscmp(a, b); }
HOST_WIDE WCHAR *wmemcpy(WCHAR *d, const WCHAR *s, size_t n) { return memcpy(d, s, n * sizeof(WCHAR)); }
HOST_WIDE WCHAR *wmemmove(WCHAR *d, const WCHAR *s, size_t n) { return memmove(d, s, n * sizeof(WCHAR)); }
HOST_WIDE WCHAR *wmemset(WCHAR *d, WCHAR c, size_t n) { size_t i; for (i = 0; i < n; i++) d[i] = c; return d; }
HOST_WIDE WCHAR *wmemchr(const WCHAR *s, WCHAR c, size_t n) { for (; n; n--, s++) { if (*s == c) return (WCHAR *)s; } return NULL; }
HOST_WIDE int wmemcmp(const WCHAR *a, const WCHAR *b, size_t n) { for (; n; n--, a++, b++) { if (*a != *b) return *a < *b ? -1 : 1; } return 0; }
/* long has 32 bits in the sources */
static long long HostWideNumber(const WCHAR *Text, WCHAR **End, int Base, long long Low, long long High)
{
    char Narrow[128], *Stop;
    size_t Length;
    long long Value;
    for (Length = 0; Length < sizeof(Narrow) - 1 && Text[Length] && Text[Length] < 0x80; Length++)
        Narrow[Length] = (char)Text[Length];
    Narrow[Length] = 0;
    Value = strtoll(Narrow, &Stop, Base);
    if (End)
        *End = (WCHAR *)Text + (Stop - Narrow);
    if (Value >= Low && Value <= High)
        return Value;
    errno = ERANGE;
    return Value < Low ? Low : High;
}
HOST_WIDE long wcstol(const WCHAR *Text, WCHAR **End, int Base) { return (long)HostWideNumber(Text, End, Base, -0x80000000LL, 0x7FFFFFFFLL); }
HOST_WIDE unsigned long wcstoul(const WCHAR *Text, WCHAR **End, int Base) { return (ULONG)HostWideNumber(Text, End, Base, -0xFFFFFFFFLL, 0xFFFFFFFFLL); }
HOST_WIDE int vswprintf(WCHAR *Buffer, size_t Count, const WCHAR *Format, va_list Arguments)
{
    int Length = Count ? _vsnwprintf(Buffer, Count, Format, Arguments) : -1;
    if (Length >= 0 && (size_t)Length < Count)
        return Length;
    if (Count)
        Buffer[Count - 1] = 0;
    return -1;
}
HOST_WIDE int swprintf(WCHAR *Buffer, size_t Count, const WCHAR *Format, ...) { va_list ap; int n; va_start(ap, Format); n = vswprintf(Buffer, Count, Format, ap); va_end(ap); return n; }
HOST_WIDE WCHAR *fgetws(WCHAR *Buffer, int Count, FILE *File)
{
    int c = 0, n = 0;
    while (n < Count - 1 && c != '\n' && (c = fgetc(File)) != EOF)
        Buffer[n++] = (WCHAR)c;
    if (Count > 0)
        Buffer[n] = 0;
    return n ? Buffer : NULL;
}
ULONG HostChecks, HostCheckFailures;

/* An IRP as a dispatch routine receives it: its first stack location is current */
VOID HostInitializeIrp(PIRP Irp, USHORT Size, CCHAR StackSize)
{
    IoInitializeIrp(Irp, Size, StackSize);
    IoSetNextIrpStackLocation(Irp);
}
PIRP HostAllocateIrp(CCHAR StackSize)
{
    USHORT Size = IoSizeOfIrp(StackSize);
    PIRP Irp = calloc(1, Size);
    if (!Irp)
        HostFail("no memory for an IRP");
    HostInitializeIrp(Irp, Size, StackSize);
    return Irp;
}
WEAK VOID IoSetStartIoAttributes(PDEVICE_OBJECT DeviceObject, BOOLEAN DeferredStartIo, BOOLEAN NonCancelable) { (void)DeviceObject; (void)DeferredStartIo; (void)NonCancelable; }

/* The Microsoft C library names the host C library lacks */
/* The Microsoft sizes in a format, as the host C library writes them: I64, I for a pointer size, and a 32-bit long */
static const char *HostFormat(const char *Format, char *Out, size_t Size)
{
    size_t n = 0;

    while (*Format && n + 4 < Size)
    {
        if ((Out[n++] = *Format++) != '%')
            continue;
        while (*Format && strchr("-+ #0123456789.*", *Format) && n + 4 < Size)
            Out[n++] = *Format++;
        if (Format[0] == 'I' && Format[1] == '6' && Format[2] == '4')
        {
            Format += 3;
            Out[n++] = 'l';
            Out[n++] = 'l';
        }
        else if (Format[0] == 'I' && Format[1] == '3' && Format[2] == '2')
        {
            Format += 3;
        }
        else if (Format[0] == 'I')
        {
            Format++;
            Out[n++] = 'l';
        }
        else if (Format[0] == 'l' && Format[1] && strchr("diouxX", Format[1]))
        {
            Format++;
        }
        else if (Format[0] == 'l' && Format[1] == 'l')
        {
            Out[n++] = *Format++;
            Out[n++] = *Format++;
        }
        if (*Format)
            Out[n++] = *Format++;
    }
    if (*Format)
        HostFail("format of more than %zu characters", Size);
    Out[n] = 0;
    return Out;
}
/* A narrow format with a wide argument (%ws, %S, %ls, %wZ) or an ANSI_STRING (%Z), which the host C library lacks */
static int HostHasWindowsString(const char *Format)
{
    while ((Format = strchr(Format, '%')) != NULL)
    {
        Format += 1 + strspn(Format + 1, "-+ #0123456789.*");
        if (*Format == 'w' || *Format == 'S' || *Format == 'Z' || !strncmp(Format, "ls", 2))
            return 1;
        if (*Format)
            Format++;
    }
    return 0;
}
static int HostFormatWide(char *Buffer, size_t Count, const char *Format, va_list Arguments)
{
    WCHAR Wide[2048], Text[2048];
    size_t n = 0, i;
    int Length;

    while (*Format && n + 3 < _countof(Wide))
    {
        if ((Wide[n++] = *Format++) != '%')
            continue;
        while (*Format && strchr("-+ #0123456789.*", *Format) && n + 3 < _countof(Wide))
            Wide[n++] = *Format++;
        if (*Format == 's' || *Format == 'S')
            Wide[n++] = *Format == 's' ? 'h' : 'w';
        if (*Format)
            Wide[n++] = *Format++;
    }
    Wide[n] = 0;
    Length = *Format ? -1 : _vsnwprintf(Text, _countof(Text), Wide, Arguments);
    if (Length < 0)
        HostFail("format or text of more than %zu characters", _countof(Text));
    for (i = 0; i < (size_t)Length && i < Count; i++)
        Buffer[i] = (char)Text[i];
    if ((size_t)Length < Count)
        Buffer[Length] = 0;
    return (!Buffer && Count == 0) || (size_t)Length <= Count ? Length : -1;
}
int _vsnprintf(char *Buffer, size_t Count, const char *Format, va_list Arguments)
{
    char Host[2048], *Text;
    size_t Size = Count + 1, Copy;
    int n;

    if (HostHasWindowsString(Format))
        return HostFormatWide(Buffer, Count, Format, Arguments);
    if (!Size)
        HostFail("printf count of zero bytes wrapped");
    Text = malloc(Size);
    if (!Text)
        HostFail("no memory for printf output");
    n = vsnprintf(Text, Size, HostFormat(Format, Host, sizeof(Host)), Arguments);
    if (n >= 0)
    {
        Copy = (size_t)n < Count ? (size_t)n : Count;
        if (Copy)
            memcpy(Buffer, Text, Copy);
        if ((size_t)n < Count)
            Buffer[n] = 0;
    }
    free(Text);
    if (n < 0)
        return -1;
    return (!Buffer && Count == 0) || (size_t)n <= Count ? n : -1;
}
int _snprintf(char *Buffer, size_t Count, const char *Format, ...) { va_list ap; int n; va_start(ap, Format); n = _vsnprintf(Buffer, Count, Format, ap); va_end(ap); return n; }
int _stricmp(const char *a, const char *b) { return strcasecmp(a, b); }
unsigned long long _strtoui64(const char *String, char **End, int Base) { return strtoull(String, End, Base); }
int _strnicmp(const char *a, const char *b, size_t n) { return strncasecmp(a, b, n); }
WCHAR *_wcsupr(WCHAR *s) { WCHAR *p; for (p = s; *p; p++) *p = HostUpcase(*p); return s; }
WCHAR *_wcslwr(WCHAR *s) { WCHAR *p; for (p = s; *p; p++) *p = HostDowncase(*p); return s; }

/* amd64 exports these under their plain names; x86 macros map them to the f variants above */
WEAK PLIST_ENTRY ExInterlockedInsertTailList(PLIST_ENTRY ListHead, PLIST_ENTRY Entry, PKSPIN_LOCK Lock) { return ExfInterlockedInsertTailList(ListHead, Entry, Lock); }
WEAK PLIST_ENTRY ExInterlockedInsertHeadList(PLIST_ENTRY ListHead, PLIST_ENTRY Entry, PKSPIN_LOCK Lock) { return ExfInterlockedInsertHeadList(ListHead, Entry, Lock); }
WEAK PLIST_ENTRY ExInterlockedRemoveHeadList(PLIST_ENTRY ListHead, PKSPIN_LOCK Lock) { return ExfInterlockedRemoveHeadList(ListHead, Lock); }

/* Wrappers over the routines a test usually replaces, so replacing those catches every path */
WEAK VOID ExFreePoolWithTag(PVOID P, ULONG Tag) { (void)Tag; ExFreePool(P); }
WEAK PVOID ExAllocatePool(POOL_TYPE PoolType, SIZE_T NumberOfBytes) { return ExAllocatePoolWithTag(PoolType, NumberOfBytes, 'enoN'); }
WEAK PVOID ExAllocatePoolWithQuota(POOL_TYPE PoolType, SIZE_T NumberOfBytes) { return ExAllocatePoolWithTag(PoolType, NumberOfBytes, 'enoN'); }

/* Kernel-internal lock routines kernel sources call; synch level is that of a multiprocessor kernel */
#ifndef SYNCH_LEVEL
#define SYNCH_LEVEL 12
#endif
WEAK VOID KeAcquireInStackQueuedSpinLockRaiseToSynch(PKSPIN_LOCK SpinLock, PKLOCK_QUEUE_HANDLE LockHandle)
{
    LockHandle->LockQueue.Lock = SpinLock;
    LockHandle->OldIrql = KfRaiseIrql(SYNCH_LEVEL);
    KefAcquireSpinLockAtDpcLevel(SpinLock);
}
WEAK KIRQL KeAcquireSpinLockRaiseToSynch(PKSPIN_LOCK SpinLock) { KIRQL Old = KfRaiseIrql(SYNCH_LEVEL); KefAcquireSpinLockAtDpcLevel(SpinLock); return Old; }
static KSPIN_LOCK HostQueuedLocks[LockQueueMaximumLock];
WEAK KIRQL KeAcquireQueuedSpinLock(KSPIN_LOCK_QUEUE_NUMBER Number) { return KeAcquireSpinLockRaiseToDpc(&HostQueuedLocks[Number]); }
WEAK KIRQL KeAcquireQueuedSpinLockRaiseToSynch(KSPIN_LOCK_QUEUE_NUMBER Number) { return KeAcquireSpinLockRaiseToSynch(&HostQueuedLocks[Number]); }
WEAK VOID KeReleaseQueuedSpinLock(KSPIN_LOCK_QUEUE_NUMBER Number, KIRQL OldIrql) { KeReleaseSpinLock(&HostQueuedLocks[Number], OldIrql); }
WEAK LOGICAL KeTryToAcquireQueuedSpinLock(KSPIN_LOCK_QUEUE_NUMBER Number, PKIRQL OldIrql)
{
    *OldIrql = KfRaiseIrql(DISPATCH_LEVEL);
    if (KeTryToAcquireSpinLockAtDpcLevel(&HostQueuedLocks[Number]))
        return TRUE;
    KeLowerIrql(*OldIrql);
    return FALSE;
}
