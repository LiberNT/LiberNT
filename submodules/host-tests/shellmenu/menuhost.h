/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Compile the menu band of the shell and its toolbars on the host
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <assert.h>
#include <ctype.h>
#include <new>
#include <stdarg.h>
#include <stdio.h>
#include <sys/mman.h>
#include <sys/prctl.h>
#include <sys/wait.h>
#include <unistd.h>
#include <wctype.h>
#include <hostcheck.h>
#include <limits.h>

#define _tcslen wcslen
#define _tcscmp wcscmp
#define __MINGW_ATTRIB_UNUSED __attribute__((unused))
#define _memicmp(First, Second, Size) memcmp(First, Second, Size)

/* No menu formats a text */
static int HostCountWide(const wchar_t *, va_list) { return -1; }
static int HostCount(const char *, va_list) { return -1; }
static int HostFormatWide(wchar_t *, const wchar_t *, va_list) { return -1; }
#define _vscwprintf HostCountWide
#define _vscprintf HostCount
#define _vswprintf HostFormatWide

inline int HostIntrinsic_InterlockedIncrement(long volatile *Value) { return __atomic_add_fetch(Value, 1, __ATOMIC_SEQ_CST); }
inline int HostIntrinsic_InterlockedDecrement(long volatile *Value) { return __atomic_sub_fetch(Value, 1, __ATOMIC_SEQ_CST); }

static wchar_t *HostCopyWide(wchar_t *Target, const wchar_t *Source, size_t Count)
{
    return (wchar_t *)memcpy(Target, Source, Count * sizeof(wchar_t));
}
#define wmemcpy HostCopyWide

#define WIN32_NO_STATUS
#define COM_NO_WINDOWS_H
#include <windef.h>
#include <winbase.h>
#include <wingdi.h>
#include <winuser.h>
#include <shlobj.h>
#include <shellapi.h>
#include <shlobj_undoc.h>
#include <shlguid_undoc.h>
#include <shdeprecated.h>
#include <tchar.h>

/* A window that is asked for something exists */
#define ATLASSERT(Condition) HOST_CHECK(Condition)

/* A long of the target has 32 bits. A variant has a constructor for each of the two types */
#include <atlcore.h>
#include <atlcomcli.h>
#define long int
#include <atlbase.h>
#include <atlcom.h>
#include <atlwin.h>
#include <atlstr.h>
#include "dll/win32/shell32/shellmenu/shellmenu.h"
#include <commoncontrols.h>
#include <shlwapi_undoc.h>
#include <vssym32.h>

/* Memory of a new object holds no zeros */
static int HostObjects;
const std::nothrow_t std::nothrow = std::nothrow_t();
void *operator new(size_t Size)
{
    HostObjects++;
    return memset(malloc(Size), 0xCD, Size);
}
void *operator new(size_t Size, const std::nothrow_t &) noexcept
{
    return operator new(Size);
}
void operator delete(void *Memory) noexcept
{
    HostObjects -= Memory != NULL;
    free(Memory);
}
void operator delete(void *Memory, size_t) noexcept { operator delete(Memory); }

#include "dll/win32/shell32/shellmenu/CMenuBand.cpp"
/* The macro takes the name of a method */
#undef SubclassWindow
/* A debug channel can only be named once */
#undef WINE_DEFAULT_DEBUG_CHANNEL
#define WINE_DEFAULT_DEBUG_CHANNEL(Name) static_assert(TRUE, #Name)
#include "dll/win32/shell32/shellmenu/menutoolbar.cpp"
#include "dll/win32/shell32/shellmenu/menutracking.cpp"
#include "dll/win32/shell32/shellmenu/menuitems.cpp"
#include "dll/win32/shell32/shellmenu/menufolder.cpp"
#undef long
