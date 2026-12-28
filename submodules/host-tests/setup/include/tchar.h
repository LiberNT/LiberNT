/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The part of the C runtime tchar.h Setup uses, for a host C library that has none
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once
#define _T(x) L##x
#define _TEXT(x) L##x
