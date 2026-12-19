/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Statically import VerifyConsoleIoHandle from kernelbase for the compatibility binding test
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define WIN32_NO_STATUS
#include <windef.h>
#include <winbase.h>
#include <wincon.h>
#include <wincon_undoc.h>

BOOL
WINAPI
VerifyConsoleIoHandleOldImport(
    _In_ HANDLE IoHandle)
{
    return VerifyConsoleIoHandle(IoHandle);
}
