/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The shell link of windows.storage with files, item lists and streams that only exist here
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#define _PRECOMP_H__
#include <assert.h>
#include <stdarg.h>
#include <stdio.h>
#include <ctype.h>
#include <wctype.h>
#define _tcslen wcslen
#define _tcscmp wcscmp
#define __MINGW_ATTRIB_UNUSED __attribute__((unused))
#define ASSERT(Condition) HOST_CHECK(Condition)
#include <hostcheck.h>
#define _memicmp(First, Second, Size) memcmp(First, Second, Size)

static int HostCountWide(const wchar_t *Format, va_list Arguments)
{
    static wchar_t Text[0x20000];
    va_list Copy;
    int Count;

    /* The caller formats with the same arguments afterwards */
    va_copy(Copy, Arguments);
    Count = _vsnwprintf(Text, _countof(Text), Format, Copy);
    va_end(Copy);
    return Count;
}

static wchar_t *HostCopyWide(wchar_t *Target, const wchar_t *Source, size_t Count)
{
    return (wchar_t *)memcpy(Target, Source, Count * sizeof(wchar_t));
}

#define wmemcpy HostCopyWide
#define _vscwprintf HostCountWide
#define _vscprintf(Format, Arguments) vsnprintf(NULL, 0, Format, Arguments)
#define _vswprintf(Buffer, Format, Arguments) _vsnwprintf(Buffer, 0x20000, Format, Arguments)

inline int HostIntrinsic_InterlockedIncrement(long volatile *Value) { return __atomic_add_fetch(Value, 1, __ATOMIC_SEQ_CST); }
inline int HostIntrinsic_InterlockedDecrement(long volatile *Value) { return __atomic_sub_fetch(Value, 1, __ATOMIC_SEQ_CST); }

#define COBJMACROS
#define WIN32_NO_STATUS
#include <windef.h>
#ifndef MAXUSHORT
#define MAXUSHORT 0xffff
#endif
#include <winbase.h>
#include <winreg.h>
#include <wingdi.h>
#include <winuser.h>
#include <wincon.h>
#include <shlwapi.h>
#include <shlobj.h>
#include <shlguid.h>
#include <shellapi.h>
#include <commctrl.h>
#include <commoncontrols.h>
#include <strsafe.h>
#include <atlbase.h>
#include <atlcom.h>
#include <atlstr.h>
#include <atlcoll.h>
#include <atlsimpcoll.h>
#include <comctl32_undoc.h>
#include <shlobj_undoc.h>
#include <shlguid_undoc.h>
#include <shlwapi_undoc.h>
#include <undocshell.h>
#include <shellutils.h>
#include <wine/debug.h>
#include "dll/win32/shell32/wine/pidl.h"
#include "dll/win32/shell32/debughlp.h"
#include "dll/win32/shell32/wine/shell32_main.h"
#include "dll/win32/shell32/shresdef.h"

EXTERN_C HRESULT SHELL_GetUIObjectOfAbsoluteItem(HWND Window, PCIDLIST_ABSOLUTE Item, REFIID Interface, void **Object);
DWORD SHGetAttributes(IShellFolder *Folder, LPCITEMIDLIST Item, DWORD Attributes);

/* The runtime of the tests is built without the sanitizer, which has to see every write */
static wchar_t *HostCopyText(wchar_t *Target, const wchar_t *Source)
{
    size_t i = 0;

    do
        Target[i] = Source[i];
    while (Source[i++]);
    return Target;
}

/* The C library of the host has wider characters */
static wchar_t *HostFindAny(const wchar_t *Text, const wchar_t *Any)
{
    for (; *Text; Text++)
    {
        if (wcschr(Any, *Text))
            return const_cast<wchar_t *>(Text);
    }
    return NULL;
}

#define wcscpy HostCopyText
#define wcspbrk HostFindAny

#include "dll/win32/shell32/linkobject.h"
#include "dll/win32/windows.storage/linkdrop.cpp"
#include "dll/win32/windows.storage/linkfields.cpp"
#include "dll/win32/windows.storage/linkfile.cpp"
#include "dll/win32/windows.storage/linkicon.cpp"
#include "dll/win32/windows.storage/linkmenu.cpp"
#include "dll/win32/windows.storage/linkproperties.cpp"
#include "dll/win32/windows.storage/linkresolve.cpp"
#include "dll/win32/windows.storage/linkstream.cpp"
#include "dll/win32/windows.storage/linktarget.cpp"
