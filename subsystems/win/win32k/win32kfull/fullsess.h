/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The full driver's share of each session's state
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include "../include/w32ksession.h"

FORCEINLINE
PVOID
W32kFullSessionArea(VOID)
{
    PW32K_SESSION_STATE State = W32GetSessionState();
    PVOID Area;

    ASSERT(State != NULL);
    Area = ReadPointerAcquire((PVOID volatile *)&State->FullState);
    ASSERT(Area != NULL);
    return Area;
}

#define W32K_FULL_SESSION(Name, Type) W32K_SESSION_PART_OF(W32kFullSessionArea(), Name, Type)
