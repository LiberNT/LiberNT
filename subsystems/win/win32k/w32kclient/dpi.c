/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The DPI awareness of the calling thread on the client side
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdarg.h>

#include "ntstatus.h"
#define WIN32_NO_STATUS
#include "windef.h"
#include "winbase.h"
#include "wingdi.h"
#include "winuser.h"
#include "ntuser.h"

#include <w32kshared.h>
#include "w32kclientp.h"

static LONG W32kClientProcessContext;

/* The context of a process changes once at most, away from unaware. Each module that links this library has a copy of
 * the answer; only user32, where the change is made, may keep "unaware". */
ULONG
W32kClientProcessDpiContext(VOID)
{
    ULONG Context = (ULONG)ReadNoFence(&W32kClientProcessContext);

    if (Context != 0)
        return Context;
    Context = NtUserGetProcessDpiAwarenessContext(NULL);
    if (NTUSER_DPI_CONTEXT_GET_AWARENESS(Context) != DPI_AWARENESS_UNAWARE)
        WriteNoFence(&W32kClientProcessContext, (LONG)Context);
    return Context;
}

VOID
W32kClientProcessDpiChanged(VOID)
{
    WriteNoFence(&W32kClientProcessContext, (LONG)NtUserGetProcessDpiAwarenessContext(NULL));
}

/* The system DPI when the thread sees the logical pixels of 96 DPI instead, otherwise 0 */
ULONG
W32kClientVirtualDpi(VOID)
{
    const W32K_USER_SYSTEM_INFO *System = W32kClientSystemInfo();
    ULONG Dpi = System != NULL ? ReadULongNoFence(&System->VirtualDpi) : 0;
    ULONG Context;

    if (Dpi == 0)
        return 0;
    Context = NtUserGetThreadInfo()->dpi_context;
    if (Context == 0)
        Context = W32kClientProcessDpiContext();
    return NTUSER_DPI_CONTEXT_GET_AWARENESS(Context) == DPI_AWARENESS_UNAWARE ? Dpi : 0;
}
