/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Environment for compiling the HAL ACPI mode switch against fake ports
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#ifndef ACPIMODE_TEST_SHIM_H
#define ACPIMODE_TEST_SHIM_H

#include <stdint.h>

#define HALP_ACPI_HOST 1

#define NTAPI
#define _In_
#define TRUE 1
#define FALSE 0

typedef void VOID;
typedef uint8_t UCHAR, *PUCHAR, BOOLEAN;
typedef uint16_t USHORT, *PUSHORT;
typedef uint32_t ULONG;
typedef int32_t LONG;
typedef uint64_t ULONGLONG;
typedef int64_t LONGLONG;
typedef uintptr_t ULONG_PTR;
typedef union _LARGE_INTEGER
{
    struct
    {
        ULONG LowPart;
        LONG HighPart;
    };
    LONGLONG QuadPart;
} LARGE_INTEGER, PHYSICAL_ADDRESS;

#define ANYSIZE_ARRAY 1
#define DUMMYUNIONNAME
#define RTL_SIZEOF_THROUGH_FIELD(type, field) (offsetof(type, field) + sizeof(((type *)0)->field))
#define DPRINT1(...) ((void)0)
#define ASSERT(x) do { if (!(x)) abort(); } while (0)

#include <stddef.h>
#include <stdlib.h>
#include <drivers/acpi/acpi.h>

USHORT READ_PORT_USHORT(PUSHORT Port);
VOID WRITE_PORT_UCHAR(PUCHAR Port, UCHAR Value);
VOID NTAPI KeStallExecutionProcessor(ULONG MicroSeconds);

#endif
