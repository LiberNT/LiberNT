/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Start of the window manager and GDI driver
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define _W32KFULL_

#include <ntifs.h>
#include <windef.h>

#include "../include/w32kbase.h"
#include "../include/w32kfull.h"

NTSTATUS
NTAPI
DriverEntry(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_ PUNICODE_STRING RegistryPath)
{
    UNREFERENCED_PARAMETER(DriverObject);
    UNREFERENCED_PARAMETER(RegistryPath);
    return STATUS_SUCCESS;
}
