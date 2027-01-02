/*
 * PROJECT:     LiberNT AMD64 emulation host
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     One entry of the callback table for each callback of the window manager
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdarg.h>
#include <ntstatus.h>
#define WIN32_NO_STATUS
#define __WINESRC__
#include <windef.h>
#include <winbase.h>
#include <wine/ntuser.h>
#include "usercallback.h"

#define USER32_CALLBACK_ENTRY(Name) \
    static NTSTATUS NTAPI EmuCallback##Name(_In_ PVOID Argument, _In_ ULONG Length) \
    { \
        return EmuUserCallback(NtUser##Name, Argument, Length); \
    }
ALL_USER32_CALLBACKS
#undef USER32_CALLBACK_ENTRY

#define USER32_CALLBACK_ENTRY(Name) [NtUser##Name] = EmuCallback##Name,
const EMU_USER_CALLBACK EmuCallbackTable[] =
{
    ALL_USER32_CALLBACKS
};
#undef USER32_CALLBACK_ENTRY
