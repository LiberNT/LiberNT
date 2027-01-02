/*
 * PROJECT:     LiberNT Runtime Library
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Private nonblocking two-word sequenced-list head protocol
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */
#pragma once
#include <stdint.h>

#define ALPHA_SLIST_CPUS 64u
#define ALPHA_SLIST_SEQUENCE_MASK UINT64_C(0xffffffffffff)

typedef struct AlphaSListValue
{
    uint64_t Alignment;
    uint64_t Region;
} AlphaSListValue;

enum { AlphaSListSuccess, AlphaSListChanged, AlphaSListInvalid };

#ifdef __cplusplus
extern "C" {
#endif

int AlphaSListRead(uint64_t *Head, unsigned Cpu, AlphaSListValue *Value);
int AlphaSListUpdate(uint64_t *Head, unsigned Cpu, const AlphaSListValue *Expected,
    const AlphaSListValue *Desired);

#ifdef __cplusplus
}
#endif
