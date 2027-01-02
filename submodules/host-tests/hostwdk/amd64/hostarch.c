/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Weak default amd64 processor routines for host tests
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntifs.h>
#include <hostrt.h>

#define WEAK __attribute__((weak))

#if defined(__x86_64__)
#define HOST_CPUID(Info, Function, SubFunction) __asm__ __volatile__("cpuid" : "=a"((Info)[0]), "=b"((Info)[1]), "=c"((Info)[2]), "=d"((Info)[3]) : "a"(Function), "c"(SubFunction))
#else
#define HOST_CPUID(Info, Function, SubFunction) ((void)(Info), HostFail("cpuid %#x.%#x on a host without it", Function, SubFunction))
#endif

_Thread_local ULONG64 HostCr8;

/* The processor control block is embedded at 0x180 (KIPCR, 0xd080 bytes in all), its CurrentThread 8 bytes in */
#define HOST_PRCB_OFFSET 0x180
VOID HostArchInitializeProcessorBlock(PUCHAR Pcr, PVOID Thread)
{
    *(ULONG64 *)(Pcr + FIELD_OFFSET(KPCR, Self)) = (ULONG64)(ULONG_PTR)Pcr;
    *(ULONG64 *)(Pcr + FIELD_OFFSET(KPCR, CurrentPrcb)) = (ULONG64)(ULONG_PTR)(Pcr + HOST_PRCB_OFFSET);
    *(ULONG64 *)(Pcr + HOST_PRCB_OFFSET + 8) = (ULONG64)(ULONG_PTR)Thread;
}
WEAK UCHAR __readgsbyte(ULONG Offset) { return *HostProcessorBlock(Offset); }
WEAK USHORT __readgsword(ULONG Offset) { return *(USHORT *)HostProcessorBlock(Offset); }
WEAK ULONG __readgsdword(ULONG Offset) { return *(ULONG *)HostProcessorBlock(Offset); }
WEAK ULONG64 __readgsqword(ULONG Offset) { return *(ULONG64 *)HostProcessorBlock(Offset); }
WEAK VOID __writegsbyte(ULONG Offset, UCHAR Data) { *HostProcessorBlock(Offset) = Data; }
WEAK VOID __writegsword(ULONG Offset, USHORT Data) { *(USHORT *)HostProcessorBlock(Offset) = Data; }
WEAK VOID __writegsdword(ULONG Offset, ULONG Data) { *(ULONG *)HostProcessorBlock(Offset) = Data; }
WEAK VOID __addgsdword(ULONG Offset, ULONG Data) { *(ULONG *)HostProcessorBlock(Offset) += Data; }
WEAK VOID __writegsqword(ULONG Offset, ULONG64 Data) { *(ULONG64 *)HostProcessorBlock(Offset) = Data; }

WEAK VOID __int2c(VOID) { HostFail("assertion failure raised"); }
WEAK VOID _disable(VOID) { }
WEAK VOID _enable(VOID) { }
WEAK VOID __halt(VOID) { HostFail("halt"); }
WEAK ULONG64 __readmsr(ULONG Register) { HostFail("rdmsr %#x", Register); return 0; }
WEAK VOID __writemsr(ULONG Register, ULONG64 Value) { (void)Value; HostFail("wrmsr %#x", Register); }
WEAK VOID __cpuidex(int CpuInfo[4], int Function, int SubFunction) { HOST_CPUID(CpuInfo, Function, SubFunction); }
WEAK VOID _xsetbv(ULONG Register, ULONG64 Value) { (void)Register; (void)Value; }
WEAK VOID __cpuid(int CpuInfo[4], int Function) { __cpuidex(CpuInfo, Function, 0); }
WEAK VOID __invlpg(PVOID Address) { (void)Address; }
WEAK VOID __wbinvd(VOID) { }
/* Debug registers and descriptor table registers: one set per host thread */
static _Thread_local unsigned __int64 HostDr[8];
static _Thread_local UCHAR HostIdtr[10], HostGdtr[10];
WEAK unsigned __int64 __readdr(unsigned int DebugRegister) { return HostDr[DebugRegister & 7]; }
WEAK void __writedr(unsigned int DebugRegister, unsigned __int64 Value) { HostDr[DebugRegister & 7] = Value; }
WEAK void __lidt(void *Source) { memcpy(HostIdtr, Source, sizeof(HostIdtr)); }
WEAK void __sidt(void *Destination) { memcpy(Destination, HostIdtr, sizeof(HostIdtr)); }
WEAK void _lgdt(void *Source) { memcpy(HostGdtr, Source, sizeof(HostGdtr)); }
WEAK void _sgdt(void *Destination) { memcpy(Destination, HostGdtr, sizeof(HostGdtr)); }
#if defined(__x86_64__)
WEAK unsigned __int64 __readeflags(void) { return __builtin_ia32_readeflags_u64(); }
WEAK void __writeeflags(unsigned __int64 Value) { __builtin_ia32_writeeflags_u64(Value); }
WEAK void _mm_mfence(void) { __builtin_ia32_mfence(); }
WEAK void _mm_pause(void) { __builtin_ia32_pause(); }
WEAK void _mm_lfence(void) { __builtin_ia32_lfence(); }
WEAK void _mm_sfence(void) { __builtin_ia32_sfence(); }
WEAK void _mm_clflush(void const *Address) { __builtin_ia32_clflush(Address); }
WEAK void _mm_clflushopt(void const *Address) { __asm__ __volatile__(".byte 0x66; clflush %0" : "+m"(*(volatile char *)Address)); }
#else
WEAK unsigned __int64 __rdtsc(void) { return HostGetInterruptTime(); }
/* Interrupts enabled and the reserved bit, per host thread */
static _Thread_local unsigned __int64 HostEflags = 0x202;
WEAK unsigned __int64 __readeflags(void) { return HostEflags; }
WEAK void __writeeflags(unsigned __int64 Value) { HostEflags = Value; }
WEAK void _mm_mfence(void) { __atomic_thread_fence(__ATOMIC_SEQ_CST); }
WEAK void _mm_pause(void) { __atomic_signal_fence(__ATOMIC_SEQ_CST); }
WEAK void _mm_lfence(void) { __atomic_thread_fence(__ATOMIC_SEQ_CST); }
WEAK void _mm_sfence(void) { __atomic_thread_fence(__ATOMIC_SEQ_CST); }
WEAK void _mm_clflush(void const *Address) { (void)Address; __atomic_thread_fence(__ATOMIC_SEQ_CST); }
WEAK void _mm_clflushopt(void const *Address) { (void)Address; __atomic_thread_fence(__ATOMIC_SEQ_CST); }
#endif

WEAK UCHAR __inbyte(USHORT Port) { HostFail("in from port %#x", Port); return 0; }
WEAK USHORT __inword(USHORT Port) { HostFail("in from port %#x", Port); return 0; }
WEAK ULONG __indword(USHORT Port) { HostFail("in from port %#x", Port); return 0; }
WEAK VOID __outbyte(USHORT Port, UCHAR Data) { (void)Data; HostFail("out to port %#x", Port); }
WEAK VOID __outword(USHORT Port, USHORT Data) { (void)Data; HostFail("out to port %#x", Port); }
WEAK VOID __outdword(USHORT Port, ULONG Data) { (void)Data; HostFail("out to port %#x", Port); }
WEAK VOID __inbytestring(USHORT Port, UCHAR *Buffer, ULONG Count) { while (Count--) *Buffer++ = __inbyte(Port); }
WEAK VOID __inwordstring(USHORT Port, USHORT *Buffer, ULONG Count) { while (Count--) *Buffer++ = __inword(Port); }
WEAK VOID __indwordstring(USHORT Port, ULONG *Buffer, ULONG Count) { while (Count--) *Buffer++ = __indword(Port); }
WEAK VOID __outbytestring(USHORT Port, UCHAR *Buffer, ULONG Count) { while (Count--) __outbyte(Port, *Buffer++); }
WEAK VOID __outwordstring(USHORT Port, USHORT *Buffer, ULONG Count) { while (Count--) __outword(Port, *Buffer++); }
WEAK VOID __outdwordstring(USHORT Port, ULONG *Buffer, ULONG Count) { while (Count--) __outdword(Port, *Buffer++); }
