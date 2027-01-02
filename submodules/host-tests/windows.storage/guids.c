/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The identifiers of the shell's classes and interfaces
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
#include <shldisp.h>
#include <propsys.h>
#include <commoncontrols.h>
#include <thumbcache.h>
#include <ntquery.h>

DEFINE_GUID(GUID_NULL, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0);
DEFINE_GUID(FMTID_SummaryInformation, 0xf29f85e0, 0x4ff9, 0x1068, 0xab, 0x91, 0x08, 0x00, 0x2b, 0x27, 0xb3, 0xd9);
