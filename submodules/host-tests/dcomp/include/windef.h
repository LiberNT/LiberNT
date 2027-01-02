/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The Windows types that the expression language uses
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <stddef.h>
#include <stdint.h>

#define TRUE 1
#define FALSE 0
#define S_OK 0
#define E_INVALIDARG ((HRESULT)0x80070057)
#define E_OUTOFMEMORY ((HRESULT)0x8007000e)
#define DECLSPEC_NOINLINE __attribute__((noinline))
#define ARRAYSIZE(a) (sizeof(a) / sizeof(*(a)))
#define FIELD_OFFSET(type, field) offsetof(type, field)
#define min(a, b) ((a) < (b) ? (a) : (b))
#define max(a, b) ((a) > (b) ? (a) : (b))
#define InterlockedIncrement(p) __atomic_add_fetch(p, 1, __ATOMIC_SEQ_CST)
#define InterlockedDecrement(p) __atomic_sub_fetch(p, 1, __ATOMIC_SEQ_CST)

typedef int BOOL;
typedef int32_t LONG;
typedef uint32_t UINT;
typedef int32_t HRESULT;
typedef float FLOAT;
typedef wchar_t WCHAR;
