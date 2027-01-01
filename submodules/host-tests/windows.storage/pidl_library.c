/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The item id library of the shell; what needs a desktop folder comes from the test instead
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "library.h"
#define SHGetPathFromIDListW LibraryPathFromIDListW
#define SHBindToParent LibraryBindToParent
#define SHBindToObject LibraryBindToObject
#define ILGetDisplayNameExW LibraryDisplayNameExW
#include "dll/win32/windows.storage/wine/pidl.c"
