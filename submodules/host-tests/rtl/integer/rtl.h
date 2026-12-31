/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Fixed-width types for LARGE_INTEGER arithmetic
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <stdint.h>
#include <stdlib.h>

#define NTAPI
#define FASTCALL
#define ASSERT(Expression) do { if (!(Expression)) abort(); } while (0)

typedef int8_t CCHAR;
typedef uint16_t USHORT;
typedef int32_t LONG;
typedef uint32_t ULONG, *PULONG;
typedef int64_t LONGLONG;
typedef uint64_t ULONGLONG;
typedef struct { LONGLONG QuadPart; } LARGE_INTEGER, *PLARGE_INTEGER;
typedef struct { ULONGLONG QuadPart; } ULARGE_INTEGER;
