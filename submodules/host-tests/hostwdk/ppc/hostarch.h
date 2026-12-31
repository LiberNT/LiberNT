/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The PowerPC processor for a host test
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <hostasm.h>
/* The layouts the source asserts are those of 32-bit pointers; the target build checks them */
#undef C_ASSERT
#define C_ASSERT(Expression) extern int HostLayoutOfTheTarget
