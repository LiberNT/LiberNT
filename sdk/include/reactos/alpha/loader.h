/* SPDX-License-Identifier: GPL-3.0-only */
#pragma once
#include <stdint.h>

/* Native OSF Alpha64 proposal; this is not the historical ARC/NT64 ABI. */
#define ALPHA_NATIVE_LOADER_VERSION 1u
#define ALPHA_NATIVE_OBJECT_LOADER_VERSION 2u
#define ALPHA_LOADER_KERNEL_OBJECTS UINT64_C(4)
#define ALPHA_LOADER_DIAGNOSTIC UINT64_C(1)
#define ALPHA_LOADER_SYNTHETIC_MEMORY UINT64_C(2)
typedef struct _ALPHA_LOADER_BLOCK
{
    uint32_t Version, Size;
    uint64_t Flags;
    uint64_t BootInfoVa, BootInfoBytes;
    uint32_t PhysicalAddressBits, Reserved;
    uint64_t BootPcrVa, BootPcrBytes;
    uint64_t PanicStackBaseVa, PanicStackTopVa;
    uint64_t DpcStackBaseVa, DpcStackTopVa;
    union { uint64_t Reserved2; uint64_t KernelObjectsVa; };
} ALPHA_LOADER_BLOCK, *PALPHA_LOADER_BLOCK;
#ifdef __cplusplus
static_assert(sizeof(ALPHA_LOADER_BLOCK) == 96, "Alpha loader extension width");
#else
_Static_assert(sizeof(ALPHA_LOADER_BLOCK) == 96, "Alpha loader extension width");
#endif
