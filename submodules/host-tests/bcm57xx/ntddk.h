/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Kernel types for the BCM5784M hardware layer on the host
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <stddef.h>
#include <stdint.h>

typedef uint32_t ULONG;
typedef uint16_t USHORT, *PUSHORT;
typedef uint8_t UCHAR, *PUCHAR, BOOLEAN;
typedef uint64_t ULONG64;
typedef void VOID, *PVOID;

#define TRUE 1
#define FALSE 0
#define C_ASSERT(Expression) _Static_assert(Expression, #Expression)
#define FIELD_OFFSET(Type, Field) offsetof(Type, Field)
#define ARRAYSIZE(Array) (sizeof(Array) / sizeof((Array)[0]))
#define FORCEINLINE static inline __attribute__((always_inline))
#define DbgPrint(...) ((void)0)

ULONG READ_REGISTER_ULONG(volatile ULONG *Register);
VOID WRITE_REGISTER_ULONG(volatile ULONG *Register, ULONG Value);
