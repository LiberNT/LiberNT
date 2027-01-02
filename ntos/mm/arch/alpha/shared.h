/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Portable native Alpha bootstrap mapping publication contract
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <reactos/alpha/address.h>

typedef struct AlphaSharedDataPlan
{
    uint64_t *Root, *Middle, *Leaf, *Data;
    uint64_t MiddleEntry, LeafEntry, DataEntry;
} AlphaSharedDataPlan;

int AlphaSharedDataPublish(const AlphaSharedDataPlan *Plan);
int AlphaSharedDataInitialize(const AlphaSharedDataPlan *Plan);
