/*
 * PROJECT:     LiberNT shell
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What all parts of the shell's menus need
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#pragma once

#define WIN32_NO_STATUS
#include <windef.h>
#include <winbase.h>
#include <wingdi.h>
#include <winuser.h>
#include <winreg.h>
#include <wincon.h>
#include <atlbase.h>
#include <atlcom.h>
#include <atlwin.h>
#include <atlsimpcoll.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <tchar.h>
#include <strsafe.h>
#include <shlguid_undoc.h>
#include <shlobj_undoc.h>
#include <shlwapi_undoc.h>
#include <undocshell.h>
#include "../shresdef.h"

/* The C++ library of some compilers takes the macros min and max away */
template <typename T>
inline T Smaller(T First, T Second)
{
    return First < Second ? First : Second;
}

template <typename T>
inline T Larger(T First, T Second)
{
    return First > Second ? First : Second;
}

/* A menu is a band with the entries, in a site, in the window that pops up */

/* Runs a command of an item, or the default one without a name. The command can ask the site for services */
EXTERN_C HRESULT WINAPI SHInvokeCommandWithFlagsAndSite(HWND Window, IUnknown *Site, IShellFolder *Folder, LPCITEMIDLIST Item, UINT Flags,
                                                        LPCSTR Command);

/* Gives the window with the menu in it. Without a site it closes, and lets go of the menu */
HRESULT PutMenuIntoWindow(IUnknown *Menu, IMenuPopup **Window);

/* Whether a service is one of the menus that opened from here, and not of what is around them */
static inline BOOL IsServiceBelow(REFGUID Service)
{
    return IsEqualGUID(Service, SID_SMenuBandBottomSelected) || IsEqualGUID(Service, SID_SMenuBandBottom) ||
           IsEqualGUID(Service, SID_SMenuBandChild);
}

/* A part of a menu that this library makes for itself */
template<class PART, class INTERFACE> HRESULT MakePart(INTERFACE **Made)
{
    CComObject<PART> *Part = NULL;
    const HRESULT hr = CComObject<PART>::CreateInstance(&Part);

    *Made = Part;
    if (Part)
        Part->AddRef();
    return hr;
}
