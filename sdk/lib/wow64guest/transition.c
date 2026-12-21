/*
 * PROJECT:     LiberNT WoW64
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The Wow64Transition variable of a 32-bit DLL without system call stubs
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <windef.h>

PVOID Wow64Transition = NULL;
