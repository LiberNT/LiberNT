/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Host environment for compiling sdk/lib/rtl/boot/loadertext.c
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <stddef.h>
#include <stdint.h>

typedef int32_t NTSTATUS;
typedef uint32_t ULONG, *PULONG;
typedef uint16_t USHORT, *PUSHORT, WCHAR, *PWCH, *PWCHAR;
typedef const uint16_t *PCWCH;
typedef unsigned char BOOLEAN, UCHAR, *PUCHAR;
typedef char CHAR, *PCHAR;
typedef const char *PCCH;

#define VOID void
#define FALSE 0
#define TRUE 1
#define NTAPI
#define _In_
#define _In_reads_bytes_(Size)
#define _Out_
#define _Out_opt_
#define _Out_writes_bytes_to_(Size, Count)
#define UNREFERENCED_PARAMETER(P) ((void)(P))
#define RTL_NUMBER_OF(A) (sizeof(A) / sizeof((A)[0]))
#define min(a, b) ((a) < (b) ? (a) : (b))

#define STATUS_SUCCESS ((NTSTATUS)0x00000000)
#define STATUS_BUFFER_OVERFLOW ((NTSTATUS)0x80000005)
