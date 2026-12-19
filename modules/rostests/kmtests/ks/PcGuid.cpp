/*
 * PROJECT:     LiberNT Kernel-Mode Tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Storage of the identifiers of the port class library
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

extern "C"
{
#include <ntddk.h>
}
#include <windef.h>
#define PC_NO_IMPORTS
#include <initguid.h>
#include <portcls.h>
