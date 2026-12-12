/*
 * PROJECT:     LiberNT RDP console server
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Relative file operations of the file transfers
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#pragma once
#include <windows.h>

DWORD OpenBelow(HANDLE parent, const WCHAR *name, size_t length, ACCESS_MASK access, ULONG share,
                ULONG disposition, ULONG options, HANDLE *handle);
DWORD RenameBelow(HANDLE file, HANDLE parent, const WCHAR *leaf);
