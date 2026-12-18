/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Host build environment for the ACPI identifier formatting
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <stdint.h>
#include <stdio.h>
#include <string.h>

typedef unsigned char UCHAR, BOOLEAN;
typedef char CHAR;
typedef uint16_t WCHAR, *PWCHAR;
typedef uint32_t ULONG, *PULONG;
typedef const char *PCSTR;
typedef size_t SIZE_T;
#define VOID void
#define _In_opt_

#define TRUE 1
#define FALSE 0
#define UNICODE_NULL ((WCHAR)0)

#define _In_
#define _Inout_
#define _Inout_updates_(x)
#define _Out_writes_to_(x, y)

extern int HostTestFailures;
#define ASSERT(x) do { if (!(x)) { printf("assertion failed: %s\n", #x); HostTestFailures++; } } while (0)

ULONG
AcpiFormatCompatibleId(
    _Out_writes_to_(Count, return) PWCHAR Buffer,
    _In_ ULONG Count,
    _In_ PCSTR Cid);

ULONG
AcpiFormatVendorHardwareIds(
    _Out_writes_to_(Count, return) PWCHAR Buffer,
    _In_ ULONG Count,
    _In_ PCSTR Hid,
    _In_opt_ PCSTR Sub,
    _In_ BOOLEAN HasRevision,
    _In_ ULONG Revision);

ULONG
AcpiFormatVendorCompatibleIds(
    _Out_writes_to_(Count, return) PWCHAR Buffer,
    _In_ ULONG Count,
    _In_ PCSTR Hid,
    _In_opt_ PCSTR Sub,
    _In_ BOOLEAN HasRevision,
    _In_ ULONG Revision);
