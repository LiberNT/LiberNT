/*
 * PROJECT:     LiberNT Runtime Library
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Startup metadata hooks for loader-admitted module images
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */
#pragma once
#include <windef.h>
#include <winbase.h>
#ifdef __cplusplus
extern "C" {
#endif

typedef WINBOOL (__cdecl *__mingw_dll_startup_callback)(HANDLE, DWORD, LPVOID);
int __mingw_init_ehandler(void);
WINBOOL __mingw_dll_ehandler(__mingw_dll_startup_callback Callback,
                           HANDLE Module, DWORD Reason, LPVOID Reserved);

#ifdef __cplusplus
}
#endif
