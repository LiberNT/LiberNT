/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Identifiers for the tests of sources that include uuids.h themselves
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define INITGUID
#include <stdarg.h>
#include <windef.h>
#include <winbase.h>
#include <guiddef.h>

DEFINE_GUID(GUID_NULL, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0);

#include <wtypes.h>
#include <dshow.h>
#include <dsound.h>
