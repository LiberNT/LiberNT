/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     What win32kfull.sys offers win32k.sys
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#ifdef _W32KFULL_
#define W32KFULLAPI
#else
#define W32KFULLAPI DECLSPEC_IMPORT
#endif

W32KFULLAPI NTSTATUS NTAPI W32kFullInitialize(_In_ PDRIVER_OBJECT DriverObject);
