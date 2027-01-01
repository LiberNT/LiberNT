/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The precompiled header of shell32 and windows.storage, for a test that includes one of their C++ sources
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <assert.h>
#include <stdlib.h>
#include <hostatl.h>
#define COBJMACROS
#define WIN32_NO_STATUS
#define _INC_WINDOWS
#define COM_NO_WINDOWS_H
#define NTOS_MODE_USER
#include <windef.h>
#include <winbase.h>
#include <winreg.h>
#include <wingdi.h>
#include <winuser.h>
#include <atlbase.h>
#include <shlwapi.h>
#include <ndk/rtlfuncs.h>
#include <shellapi.h>
#undef ShellExecute
static inline int _wtoi(const WCHAR *Text) { return (int)wcstol(Text, NULL, 10); }

/* The classes use long for the 32-bit LONG of the interfaces */
#define long int
#include "dll/win32/shell32/precomp.h"
#undef long
#include <hostkernel32.h>
#include <hostwine.h>

/* What the ATL module object and its trace macros call */
extern "C"
{
HOST_WEAK VOID WINAPI InitializeCriticalSection(LPCRITICAL_SECTION Section) { }
HOST_WEAK VOID WINAPI DeleteCriticalSection(LPCRITICAL_SECTION Section) { }
HOST_WEAK BOOL WINAPI GetModuleHandleExW(DWORD Flags, LPCWSTR Name, HMODULE *Module) { *Module = (HMODULE)1; return TRUE; }
HOST_WEAK VOID WINAPI OutputDebugStringA(LPCSTR Text) { }
}
