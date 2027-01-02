/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The sharing modes of the C runtime that the certificate network library names
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#pragma once
#include <stdio.h>
#include <stddef.h>

#define _SH_DENYRW 0x10
#define _SH_DENYWR 0x20

FILE *_wfsopen(const wchar_t *Path, const wchar_t *Mode, int Sharing);
