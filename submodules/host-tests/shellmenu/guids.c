/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The identifiers the shell menus use
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define WIN32_NO_STATUS
#define COBJMACROS
#include <windef.h>
#include <initguid.h>
#include <winbase.h>
#include <winuser.h>
#include <objbase.h>
#include <olectl.h>
#include <docobj.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <shlguid.h>
#include <shdeprecated.h>
#include <commoncontrols.h>

DEFINE_GUID(GUID_NULL, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0);
