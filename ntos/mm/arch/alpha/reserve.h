/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Native Alpha early RAM ownership reservation
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */
#pragma once
#include <reactos/alpha/boot.h>

int AlphaReserveBootPages(AlphaMemoryRange *Ranges, uint32_t *Count,
                         uint32_t Capacity, uint64_t First, uint64_t Pages);
