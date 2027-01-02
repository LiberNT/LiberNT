/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The real RegGetValueW for the wallpaper test, on the registry calls the test answers
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <hostcrt.h>
#include <advapi32.h>
/* The test defines these */
#pragma weak RegCloseKey
#pragma weak RegOpenKeyExW
#pragma weak RegQueryValueExW
#include "dll/win32/advapi32/reg/reg.c"
#include <hostwine.h>
#include <hostkernel32.h>
