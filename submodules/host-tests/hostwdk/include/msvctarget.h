/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Stands in for the SDK header that tells the architecture by the compiler: a test may be for another one
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#if !defined(_M_AMD64) && !defined(_M_ARM64) && !defined(_M_RISCV64) && !defined(_M_ARM) && !defined(_M_PPC)
#error hostwdk.cmake defines the architecture
#endif
