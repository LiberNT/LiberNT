/* SPDX-License-Identifier: GPL-3.0-only */
#pragma once
#include <ntdef.h>
#include <ntddk.h>
#include <reactos/alpha/boot.h>
#include <reactos/alpha/address.h>
#include "archdef.h"
#include <mm/include/miarch.h>
#ifndef MI_ASSERT
#define MI_ASSERT(x) ASSERT(x)
#endif
#include <mm/include/mipte.h>

#define MI_ALPHA_V       0x0001ULL
#define MI_ALPHA_FOR     0x0002ULL
#define MI_ALPHA_FOW     0x0004ULL
#define MI_ALPHA_FOE     0x0008ULL
#define MI_ALPHA_ASM     0x0010ULL
#define MI_ALPHA_GH      0x0060ULL
#define MI_ALPHA_KRE     0x0100ULL
#define MI_ALPHA_URE     0x0200ULL
#define MI_ALPHA_KWE     0x1000ULL
#define MI_ALPHA_UWE     0x2000ULL
#define MI_ALPHA_WRITE   (1ULL << 16)
#define MI_ALPHA_COPY    (1ULL << 17)
#define MI_ALPHA_DIRTY   (1ULL << 18)
#define MI_ALPHA_ACCESS  (1ULL << 19)
#define MI_ALPHA_EXEC    (1ULL << 20)
#define MI_ALPHA_TABLE   (1ULL << 21)
#define MI_ALPHA_LEAF    (1ULL << 22)
#define MI_ALPHA_REVOKED (1ULL << 23)
#define MI_ALPHA_SOFTWARE 0x00ff0000ULL
#define MI_ALPHA_PFN_MASK 0xffffffff00000000ULL
#define MI_ALPHA_KSEG     0xfffffc0000000000ULL
#define MI_ALPHA_SEG1     0xfffffe0000000000ULL
#define MI_ALPHA_VPTB     0xfffffffe00000000ULL
#define MI_ALPHA_ROOT_KERNEL 768
#define MI_ALPHA_ROOT_SELF 1023
/* Low positive RAM only. Sign-extended I/O apertures are board/HAL mappings. */
#define MI_ALPHA_DIRECT_RAM_BYTES (1ULL << 40)
#define MI_ALPHA_MAX_BOOT_TABLES 64

typedef struct _MI_ALPHA_PLATFORM
{
    PVOID (*MapRamFrame)(ULONG64 Frame);
    ULONG64 (*CurrentRootFrame)(VOID);
    ULONG64 (*CurrentProcessorMask)(VOID);
    VOID (*LocalInvalidate)(ULONG64 Address, ULONG64 Pages, BOOLEAN All);
    BOOLEAN (*RemoteInvalidate)(ULONG64 Processors, ULONG64 Address, ULONG64 Pages, BOOLEAN All);
    VOID (*LocalImb)(VOID);
    VOID (*Panic)(PCSTR Reason);
} MI_ALPHA_PLATFORM;

NTSTATUS MiAlphaInitialize(const AlphaBootInfo *Info, UCHAR PhysicalBits,
                           ULONG64 ActiveProcessors, const MI_ALPHA_PLATFORM *Platform);
NTSTATUS MiAlphaAdoptBoot(VOID);
NTSTATUS MiAlphaMapSharedData(ULONG64 MiddleFrame, ULONG64 LeafFrame, ULONG64 DataFrame);
NTSTATUS MiAlphaInitializeSharedData(ULONG64 MiddleFrame, ULONG64 LeafFrame, ULONG64 DataFrame);
BOOLEAN MiAlphaFrameIsRam(ULONG64 Frame);
BOOLEAN MiAlphaPfnEncodable(ULONG64 Frame);
BOOLEAN MiAlphaCanonical(ULONG64 Address);
PMI_PTE MiAlphaLookupPte(ULONG64 RootFrame, ULONG64 Address);
NTSTATUS MiAlphaTryMakeLeaf(ULONG64 Frame, ULONG Protection, ULONG Flags, PMI_PTE Result);
VOID MiAlphaPanic(PCSTR Reason);
VOID MiAlphaFlush(ULONG64 Address, ULONG64 Pages, BOOLEAN All, ULONG64 Processors);
extern MI_ALPHA_PLATFORM MiAlphaPlatform;
extern ULONG64 MiAlphaActiveProcessors;
extern UCHAR MiAlphaPhysicalBits;
extern MI_ARCH_DESCRIPTOR MiAlphaDescriptor;

static inline BOOLEAN MiAlphaLeaf(MI_PTE Pte)
{
    return (Pte & (MI_ALPHA_V | MI_ALPHA_TABLE | MI_ALPHA_LEAF)) == (MI_ALPHA_V | MI_ALPHA_LEAF);
}

static inline MI_PTE MiAlphaFaultBits(MI_PTE Pte)
{
    Pte &= ~(MI_ALPHA_FOR | MI_ALPHA_FOW | MI_ALPHA_FOE);
    if (!(Pte & MI_ALPHA_ACCESS)) Pte |= MI_ALPHA_FOR | MI_ALPHA_FOW | MI_ALPHA_FOE;
    if ((Pte & MI_ALPHA_COPY) || ((Pte & MI_ALPHA_WRITE) && !(Pte & MI_ALPHA_DIRTY))) Pte |= MI_ALPHA_FOW;
    if (!(Pte & MI_ALPHA_EXEC) || (Pte & MI_ALPHA_REVOKED)) Pte |= MI_ALPHA_FOE;
    return Pte;
}
