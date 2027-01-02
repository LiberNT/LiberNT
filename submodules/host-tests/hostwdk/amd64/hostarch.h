/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The amd64 intrinsics: weak defaults in hostarch.c a test can replace
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#ifdef __cplusplus
extern "C" {
#endif
/* Processor state: the IRQL is CR8, a per-thread host value; GS reads come from a host processor block */
#define __faststorefence() __atomic_thread_fence(__ATOMIC_SEQ_CST)
extern _Thread_local ULONG64 HostCr8;
#define __readcr8() HostCr8
#define __writecr8(v) ((void)(HostCr8 = (v)))
UCHAR __readgsbyte(ULONG Offset);
USHORT __readgsword(ULONG Offset);
ULONG __readgsdword(ULONG Offset);
ULONG64 __readgsqword(ULONG Offset);
VOID __writegsbyte(ULONG Offset, UCHAR Data);
VOID __writegsword(ULONG Offset, USHORT Data);
VOID __writegsdword(ULONG Offset, ULONG Data);
VOID __addgsdword(ULONG Offset, ULONG Data);
VOID __writegsqword(ULONG Offset, ULONG64 Data);
ULONG64 __readmsr(ULONG Register);
VOID __writemsr(ULONG Register, ULONG64 Value);
ULONG64 __readcr0(VOID);
ULONG64 __readcr2(VOID);
ULONG64 __readcr3(VOID);
ULONG64 __readcr4(VOID);
VOID __writecr0(ULONG64 Data);
VOID __writecr3(ULONG64 Data);
VOID __writecr4(ULONG64 Data);
VOID __cpuid(int CpuInfo[4], int Function);
VOID __cpuidex(int CpuInfo[4], int Function, int SubFunction);
VOID _xsetbv(ULONG Register, ULONG64 Value);
VOID __invlpg(PVOID Address);
VOID __wbinvd(VOID);
unsigned __int64 __readdr(unsigned int DebugRegister);
void __writedr(unsigned int DebugRegister, unsigned __int64 Value);
void __lidt(void *Source);
void __sidt(void *Destination);
void _lgdt(void *Source);
void _sgdt(void *Destination);
#ifndef __x86_64__
unsigned __int64 __rdtsc(void);
#endif
unsigned __int64 __readeflags(void);
void __writeeflags(unsigned __int64 Value);
void _mm_mfence(void);
void _mm_pause(void);
void _mm_lfence(void);
void _mm_sfence(void);
void _mm_clflush(void const *Address);
void _mm_clflushopt(void const *Address);
VOID __halt(VOID);
VOID __int2c(VOID);
UCHAR __inbyte(USHORT Port);
USHORT __inword(USHORT Port);
ULONG __indword(USHORT Port);
VOID __outbyte(USHORT Port, UCHAR Data);
VOID __outword(USHORT Port, USHORT Data);
VOID __outdword(USHORT Port, ULONG Data);
VOID __inbytestring(USHORT Port, UCHAR *Buffer, ULONG Count);
VOID __inwordstring(USHORT Port, USHORT *Buffer, ULONG Count);
VOID __indwordstring(USHORT Port, ULONG *Buffer, ULONG Count);
VOID __outbytestring(USHORT Port, UCHAR *Buffer, ULONG Count);
VOID __outwordstring(USHORT Port, USHORT *Buffer, ULONG Count);
VOID __outdwordstring(USHORT Port, ULONG *Buffer, ULONG Count);
#ifdef __cplusplus
}
#endif
