/*
 * PROJECT:     LiberNT Direct3D 9 API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check the calling convention of the D3D9 debug exports
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <windows.h>
#include <wine/test.h>

typedef VOID (WINAPI *D3D9_DEBUG_NOARG)(VOID);

static BOOL call_noarg_and_check_stack(D3D9_DEBUG_NOARG Function)
{
#if defined(_M_IX86) || defined(__i386__)
    DWORD StackChanged;

    __asm__ volatile (
            "pushl %%ebx\n\t"
            "movl %%esp, %%ebx\n\t"
            "call *%%eax\n\t"
            "cmpl %%ebx, %%esp\n\t"
            "setne %%al\n\t"
            "movzbl %%al, %%eax\n\t"
            "movl %%ebx, %%esp\n\t"
            "popl %%ebx\n\t"
            : "=&a" (StackChanged)
            : "0" (Function)
            : "ecx", "edx", "cc", "memory");
    return !StackChanged;
#else
    Function();
    return TRUE;
#endif
}

void func_debug_exports(void)
{
    static const char *ExportNames[] = {"DebugSetLevel", "DebugSetMute"};
    HMODULE D3D9 = GetModuleHandleW(L"d3d9.dll");
    unsigned int i;

    ok(D3D9 != NULL, "d3d9.dll is loaded\n");
    if (!D3D9)
        return;

    for (i = 0; i < ARRAYSIZE(ExportNames); ++i)
    {
        D3D9_DEBUG_NOARG Function = (D3D9_DEBUG_NOARG)GetProcAddress(D3D9, ExportNames[i]);

        ok(Function != NULL, "%s is exported\n", ExportNames[i]);
        if (Function)
            ok(call_noarg_and_check_stack(Function), "%s preserves the caller's stack\n", ExportNames[i]);
    }
}
