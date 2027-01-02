/*
 * PROJECT:     LiberNT twinapi.dll
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What the classes of this DLL share
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#pragma once

#define COBJMACROS
#define CONST_VTABLE
#include <windef.h>
#include <winbase.h>
#include <winuser.h>
#include <objbase.h>
#include <shobjidl.h>

extern LONG g_ObjectCount;

HRESULT FrameworkInputPane_Create(IUnknown **Object);
HRESULT VirtualDesktopManager_Create(IUnknown **Object);
