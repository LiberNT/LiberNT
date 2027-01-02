/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The compositor's private calls into win32k: made directly, or seen on their way from another DLL
 * COPYRIGHT:   Copyright 2026 LiberNT
 */
#pragma once

#include "../../../../subsystems/win/win32k/include/w32kdwm.h"

typedef INT (WINAPI *PFN_EXT_ESCAPE)(HDC, WCHAR *, INT, INT, INT, const char *, INT, char *);

static PFN_EXT_ESCAPE RealExtEscape;

static __inline PFN_EXT_ESCAPE
FindExtEscape(void)
{
    return (PFN_EXT_ESCAPE)(ULONG_PTR)GetProcAddress(GetModuleHandleW(L"win32u.dll"), "NtGdiExtEscape");
}

static __inline LONG
CallCompositor(ULONG_PTR Param, ULONG Routine)
{
    PFN_EXT_ESCAPE Escape = RealExtEscape ? RealExtEscape : FindExtEscape();
    W32K_DWM_CALL Call;

    Call.Routine = Routine;
    Call.Reserved = 0;
    Call.Param = Param;
    return Escape(NULL, NULL, 0, W32K_DWM_ESCAPE, sizeof(Call), (const char *)&Call, 0, NULL);
}

/* An import hook for NtGdiExtEscape that hands the compositor's calls to Handler(Param, Routine) */
#define DEFINE_COMPOSITOR_HOOK(Name, Handler) \
static INT WINAPI \
Name(HDC Dc, WCHAR *Driver, INT DriverId, INT Code, INT InputSize, const char *Input, INT OutputSize, char *Output) \
{ \
    const W32K_DWM_CALL *Call = (const W32K_DWM_CALL *)Input; \
\
    if (Code != W32K_DWM_ESCAPE || InputSize != sizeof(*Call)) \
        return RealExtEscape(Dc, Driver, DriverId, Code, InputSize, Input, OutputSize, Output); \
    return Handler((ULONG_PTR)Call->Param, Call->Routine); \
}

#define HOOK_COMPOSITOR(Module, Hook) \
    RedirectIat(Module, "win32u.dll", "NtGdiExtEscape", (ULONG_PTR)(Hook), (ULONG_PTR *)&RealExtEscape)
#define UNHOOK_COMPOSITOR(Module) \
    RestoreIat(Module, "win32u.dll", "NtGdiExtEscape", (ULONG_PTR)RealExtEscape)
