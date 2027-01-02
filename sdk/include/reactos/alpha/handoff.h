/* SPDX-License-Identifier: GPL-3.0-only */
#pragma once
#include <reactos/alpha/startup.h>
#define ALPHA_OBJECT_PLAN_MAGIC UINT64_C(0x31504f4241544e4c)
#define ALPHA_OBJECT_PLAN_VERSION 1u
#define ALPHA_FULL_PCR_RESERVATION 16384u

typedef struct AlphaKernelObjectPlan
{
    uint32_t Size, Version;
    uint64_t Magic, PcrBytes, PrcbOffset;
    uint64_t ProcessVa, ProcessBytes, ThreadVa, ThreadBytes;
    uint64_t Reserved[4];
} AlphaKernelObjectPlan;
ALPHA_STATIC_ASSERT(sizeof(AlphaKernelObjectPlan)==96,"native object plan width");
typedef struct AlphaBootObjectLayout
{
    uint64_t PcrBytes, PrcbOffset, ProcessBytes, ThreadBytes;
} AlphaBootObjectLayout;
typedef struct AlphaValidatedBoot
{
    AlphaBootInfo Info;
    AlphaStartupState State;
    AlphaBootPcr Prefix;
    AlphaKernelObjectPlan Objects;
    uint64_t LoaderVa;
} AlphaValidatedBoot;
int AlphaBuildKernelLoaderPacket(AlphaLoaderPacket *,uint64_t,const AlphaBootInfo *,uint64_t,
    const AlphaMemoryRange *,uint32_t,uint64_t,uint64_t,uint64_t,uint64_t,uint64_t,
    const AlphaKernelObjectPlan *,uint64_t);
enum AlphaStartupError KiAlphaValidateBoot(uint64_t,uint64_t,const AlphaStartupOps *,
    const AlphaBootObjectLayout *,AlphaValidatedBoot *,AlphaStartupReport *);
