/*
 * PROJECT:     LiberNT Data Driven Disk Cleaner
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Declarations shared by the classes of the library
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <stdarg.h>

#define COBJMACROS
#include <windef.h>
#include <winbase.h>
#include <winreg.h>
#include <winuser.h>
#include <objbase.h>
#include <oaidl.h>
#include <oleauto.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <strsafe.h>
#include <emptyvc.h>

#include "resource.h"

extern HINSTANCE Instance;
extern LONG ObjectCount;

HRESULT CreateCleaner(UINT Context, REFIID Iid, PVOID *Object);
HRESULT CreateTextBag(UINT Context, REFIID Iid, PVOID *Object);
