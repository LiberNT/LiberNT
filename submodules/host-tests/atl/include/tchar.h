/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Minimal TCHAR declarations for host ATL tests
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#ifndef _T
#define _T(text) L##text
#endif
#ifndef _TEXT
#define _TEXT(text) L##text
#endif
#ifndef _tcslen
#define _tcslen wcslen
#endif
#ifndef _tcscmp
#define _tcscmp wcscmp
#endif
