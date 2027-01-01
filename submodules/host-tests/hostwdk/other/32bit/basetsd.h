/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Pointer-sized types as wide as the pointers of the host, for a source of a 32-bit architecture
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#define _WIN64 1
#include_next <basetsd.h>
#undef _WIN64
