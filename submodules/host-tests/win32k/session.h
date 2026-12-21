/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The session state the window manager files find through win32k.sys
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <hostrt.h>
#include <stdlib.h>

static W32K_SESSION_STATE HostSessionState = { 1 };
static BOOLEAN HostSessionDetached;

PW32K_SESSION_STATE NTAPI W32GetSessionState(VOID)
{
    return HostSessionDetached ? NULL : &HostSessionState;
}

PVOID NTAPI W32GetUserSessionState(VOID)
{
    return HostSessionDetached ? NULL : HostSessionState.UserState;
}

static PVOID HostSessionArea(_In_reads_(Count) const PCW32K_SESSION_PART *Parts, _In_ ULONG Count)
{
    ULONG Offset = 0;
    ULONG Index;
    PUCHAR Area;

    for (Index = 0; Index < Count; Index++)
    {
        HOST_CHECK(Parts[Index]->Size != 0 && Parts[Index]->Offset != NULL);
        *Parts[Index]->Offset = Offset;
        Offset += (ULONG)ALIGN_UP_BY(Parts[Index]->Size, MEMORY_ALLOCATION_ALIGNMENT);
    }
    Area = calloc(1, Offset != 0 ? Offset : 1);
    HOST_CHECK(Area != NULL);
    for (Index = 0; Index < Count; Index++)
    {
        if (Parts[Index]->Initialize != NULL)
            Parts[Index]->Initialize(Area + *Parts[Index]->Offset);
    }
    return Area;
}

#define HOST_SESSION_AREA(Parts) HostSessionArea((Parts), RTL_NUMBER_OF(Parts))
