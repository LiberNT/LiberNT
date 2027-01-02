/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The metadata library
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <stdarg.h>
#include <windef.h>
#include <winbase.h>
#include <wine/debug.h>

#undef WINE_DEFAULT_DEBUG_CHANNEL
#undef ERR
#undef FIXME
#define WINE_DEFAULT_DEBUG_CHANNEL(Name) extern int Name##_channel
#define ERR(...) do {} while (0)
#define FIXME(...) do {} while (0)

#include "dll/win32/rometadata/assembly.c"
#include "dll/win32/rometadata/main.c"
#include "dll/win32/rometadata/mdtables.c"
