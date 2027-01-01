/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The headers of the shell and the Windows below it, for tests that build its files
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#define _PRECOMP_H__
#include <stdarg.h>
#include <string.h>
#include <limits.h>
#undef ULONG_MAX
#define ULONG_MAX 0xffffffffU
#include <alloca.h>
#include <wctype.h>
#define _alloca alloca
#define _tcslen wcslen
#define _tcscmp wcscmp
#define _wtoi(String) ((int)wcstol(String, NULL, 10))
#define _memicmp(First, Second, Size) memcmp(First, Second, Size)
#define __MINGW_ATTRIB_UNUSED __attribute__((unused))
#include <hostcheck.h>
#define ASSERT(Condition) HOST_CHECK(Condition)
#define COBJMACROS
#define WIN32_NO_STATUS
#define _INC_WINDOWS
#define COM_NO_WINDOWS_H
#include <windef.h>
#include <winbase.h>
#include <wincon.h>
#include <winreg.h>
#include <wingdi.h>
#include <winuser.h>
#include <shlwapi.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <shellapi.h>
#include <commctrl.h>
#include <commoncontrols.h>
#include <strsafe.h>
#include <atlbase.h>
#include <atlcom.h>
#include <atlsimpcoll.h>
#include <comctl32_undoc.h>
#include <shlguid_undoc.h>
#include <shlobj_undoc.h>
#include <shlwapi_undoc.h>
#include <ishellfolder_helpers.h>
#include <undocshell.h>
#include <browseui_undoc.h>
#include <shellutils.h>
#include <wine/debug.h>
#include <wine/unicode.h>
#undef TRACE
#undef WARN
#undef ERR
#undef FIXME
#define TRACE(...) ((void)0)
#define WARN(...) ((void)0)
#define ERR(...) ((void)0)
#define FIXME(...) ((void)0)
#undef WINE_DEFAULT_DEBUG_CHANNEL
#define WINE_DEFAULT_DEBUG_CHANNEL(Channel) extern int HostDebugChannel
#include "dll/win32/shell32/wine/pidl.h"
#include "dll/win32/shell32/debughlp.h"
#undef pdump
#undef pdump_always
#define pdump(Pidl) ((void)0)
#define pdump_always(Pidl) ((void)0)
#include "dll/win32/shell32/wine/shell32_main.h"
#include "dll/win32/shell32/shresdef.h"
#include "dll/win32/shell32/CEnumIDListBase.h"
#include "dll/win32/shell32/shfldr.h"
#include "dll/win32/shell32/folders/CFSFolder.h"
#include "dll/win32/shell32/droptargets/CFSDropTarget.h"
#include "dll/win32/shell32/utils.h"

#ifndef STATUS_SUCCESS
#define STATUS_SUCCESS 0
#endif
BOOL PathIsDotOrDotDotW(LPCWSTR);
BOOL PathIsValidElement(LPCWSTR);
BOOL PathIsDosDevice(LPCWSTR);
HRESULT SHILAppend(LPITEMIDLIST, LPITEMIDLIST *);
HRESULT SHIsFileSysBindCtx(IBindCtx *, WIN32_FIND_DATAW *);
DWORD BindCtx_GetMode(IBindCtx *, DWORD);
HRESULT SHELL32_DefaultContextMenuCallBack(IShellFolder *, IDataObject *, UINT);
EXTERN_C HRESULT SHELL_ShowItemIDListProperties(LPCITEMIDLIST);
EXTERN_C HRESULT SHELL32_ShowFilesystemItemsPropertiesDialogAsync(HWND, IDataObject *);
EXTERN_C HRESULT SHELL_SingleFileOperation(HWND, UINT, PCWSTR, PCWSTR, UINT, PWSTR *);

#include "fsfolder_windows.h"
