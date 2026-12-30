/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The generic text names of a UNICODE source
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#ifndef _HOST_TCHAR_H
#define _HOST_TCHAR_H

#ifndef _UNICODE
#error The host has the generic text names for UNICODE sources only
#endif

#include <hostcrt.h>

#define _T(Text) L##Text
#define _TEXT(Text) L##Text
#define _tcslen wcslen
#define _tcscpy wcscpy
#define _tcscat wcscat
#define _tcscmp wcscmp
#define _tcsncmp wcsncmp
#define _tcsicmp _wcsicmp
#define _tcschr wcschr
#define _tcsrchr wcsrchr
#define _tcsstr wcsstr
#define _totupper towupper
#define _tmain wmain

#endif
