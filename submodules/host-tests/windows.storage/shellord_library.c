/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The complete file of the shell's numbered exports, for its field parser
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "library.h"
#pragma GCC diagnostic ignored "-Wincompatible-pointer-types"
#define SHGetSetSettings LibraryGetSetSettings
#include "dll/win32/shell32/wine/shellord.c"
