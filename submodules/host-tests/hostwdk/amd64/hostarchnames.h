/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Host names of the amd64 intrinsics
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define __readgsbyte HostIntrinsic__readgsbyte
#define __readgsword HostIntrinsic__readgsword
#define __readgsdword HostIntrinsic__readgsdword
#define __readgsqword HostIntrinsic__readgsqword
#define __writegsbyte HostIntrinsic__writegsbyte
#define __writegsword HostIntrinsic__writegsword
#define __writegsdword HostIntrinsic__writegsdword
#define __addgsdword HostIntrinsic__addgsdword
#define __writegsqword HostIntrinsic__writegsqword
#define __readmsr HostIntrinsic__readmsr
#define __writemsr HostIntrinsic__writemsr
#define __readcr0 HostIntrinsic__readcr0
#define __readcr2 HostIntrinsic__readcr2
#define __readcr3 HostIntrinsic__readcr3
#define __readcr4 HostIntrinsic__readcr4
#define __writecr0 HostIntrinsic__writecr0
#define __writecr3 HostIntrinsic__writecr3
#define __writecr4 HostIntrinsic__writecr4
#define __cpuid HostIntrinsic__cpuid
#define __cpuidex HostIntrinsic__cpuidex
#define _xsetbv HostIntrinsic_xsetbv
#define __invlpg HostIntrinsic__invlpg
#define __wbinvd HostIntrinsic__wbinvd
#define __readdr HostIntrinsic__readdr
#define __writedr HostIntrinsic__writedr
#define __lidt HostIntrinsic__lidt
#define __sidt HostIntrinsic__sidt
#define _lgdt HostIntrinsic_lgdt
#define _sgdt HostIntrinsic_sgdt
#define __readeflags HostIntrinsic__readeflags
#define __writeeflags HostIntrinsic__writeeflags
#define _mm_mfence HostIntrinsic_mm_mfence
#define _mm_pause HostIntrinsic_mm_pause
#define _mm_lfence HostIntrinsic_mm_lfence
#define _mm_sfence HostIntrinsic_mm_sfence
#define _mm_clflush HostIntrinsic_mm_clflush
#define _mm_clflushopt HostIntrinsic_mm_clflushopt
#define __halt HostIntrinsic__halt
#define __int2c HostIntrinsic__int2c
#define __inbyte HostIntrinsic__inbyte
#define __inword HostIntrinsic__inword
#define __indword HostIntrinsic__indword
#define __outbyte HostIntrinsic__outbyte
#define __outword HostIntrinsic__outword
#define __outdword HostIntrinsic__outdword
#define __inbytestring HostIntrinsic__inbytestring
#define __inwordstring HostIntrinsic__inwordstring
#define __indwordstring HostIntrinsic__indwordstring
#define __outbytestring HostIntrinsic__outbytestring
#define __outwordstring HostIntrinsic__outwordstring
#define __outdwordstring HostIntrinsic__outdwordstring
#if !defined(__x86_64__)
/* Routines of wdm.h on amd64, and builtins of an ARM64 compiler */
#define _InterlockedAdd HostIntrinsic_InterlockedAdd
#define _InterlockedAdd64 HostIntrinsic_InterlockedAdd64
#endif
