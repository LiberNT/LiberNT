/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Host types for the HAL table validator and ACPI cache test
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#pragma once

#include <stddef.h>
#include <stdint.h>

#define HALP_ACPI_HOST 1
#define NTAPI
#define _In_
#define _In_reads_bytes_(n)
#define _Out_
#define _Out_opt_
#define _Out_writes_bytes_opt_(n)

typedef void VOID, *PVOID;
typedef const char *PCSTR;
typedef uint8_t BOOLEAN, UCHAR, *PUCHAR;
typedef uint32_t ULONG, *PULONG;
typedef uint64_t ULONGLONG;

#define FALSE 0
#define TRUE 1
#define MAXULONG UINT32_MAX
#define C_ASSERT(expr) _Static_assert(expr, #expr)
#define RTL_NUMBER_OF(a) (sizeof(a) / sizeof((a)[0]))
