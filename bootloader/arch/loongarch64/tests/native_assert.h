/*
 * PROJECT:     LiberNT Native API tests
 * LICENSE:     GPL-3.0 (https://spdx.org/licenses/GPL-3.0)
 * PURPOSE:     Stop the PLV3 probe on RTL assertions before debugger services exist
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <rtl.h>

#if DBG
#undef ASSERT
#define ASSERT(Expression) ((Expression) ? (void)0 : __builtin_trap())
#endif
