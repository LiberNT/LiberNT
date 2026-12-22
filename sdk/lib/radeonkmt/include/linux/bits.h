/*
 * PROJECT:     LiberNT Radeon user-mode transport
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Define bit masks for the Radeon UAPI
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once
#ifndef BIT
#define BIT(nr) (1UL << (nr))
#endif
#ifndef BIT_ULL
#define BIT_ULL(nr) (1ULL << (nr))
#endif
