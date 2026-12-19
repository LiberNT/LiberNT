/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Debug assertion macros for ATL sources built against the host C library
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#ifndef _ASSERTE
#define _ASSERTE(expr) ((void)0)
#endif
#ifndef _ASSERT
#define _ASSERT(expr) ((void)0)
#endif

#ifndef _CRT_WARN
#define _CRT_WARN 0
#endif
#ifndef _CrtDbgReport
#define _CrtDbgReport(...) (0)
#endif
#ifndef _CrtDbgReportW
#define _CrtDbgReportW(...) (0)
#endif
