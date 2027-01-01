/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The text macros the display control panel uses
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <wchar.h>

#define _T(Text) L##Text
#define _tcscmp wcscmp
#define _tcslen wcslen
#define _stprintf _swprintf
#define _sntprintf _snwprintf

int _swprintf(wchar_t *Buffer, const wchar_t *Format, ...);
int _snwprintf(wchar_t *Buffer, size_t Length, const wchar_t *Format, ...);
