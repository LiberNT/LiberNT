/*
 * PROJECT:     LiberNT RTL host tests
 * LICENSE:     GPL-3.0 (https://spdx.org/licenses/GPL-3.0)
 * PURPOSE:     Compile the LoongArch64 unwinder with the target register layout
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <assert.h>
#include <stdint.h>
#include <stddef.h>
#include <string.h>

#define NTAPI
#define DECLSPEC_ALIGN(n) __attribute__((aligned(n)))
#define TRUE 1
#define FALSE 0
#define MAXULONG UINT32_MAX
#define MAXULONG_PTR UINTPTR_MAX
#define FIELD_OFFSET(t, f) offsetof(t, f)
#define RTL_NUMBER_OF(a) (sizeof(a) / sizeof((a)[0]))
#define C_ASSERT(c) _Static_assert(c, #c)
#define ASSERT(c) assert(c)
#define UNREFERENCED_PARAMETER(p) ((void)(p))
#define NT_SUCCESS(s) ((s) >= 0)
#define RtlZeroMemory(p, n) memset(p, 0, n)
#define RtlCopyMemory(d, s, n) memcpy(d, s, n)

typedef void VOID, *PVOID;
typedef uint8_t BOOLEAN, *PBOOLEAN, UCHAR, *PUCHAR;
typedef uint32_t ULONG, *PULONG;
typedef uint64_t ULONG64, *PULONG64, ULONG_PTR, *PULONG_PTR;
typedef int32_t NTSTATUS;
typedef int32_t LONG;
typedef void (*PEXCEPTION_ROUTINE)(void);

#include <psdk/ntstatus.h>
#include <xdk/loongarch64/ketypes.h>

#define _WIN64 1
#define __unaligned
#define UNALIGNED
#define ANYSIZE_ARRAY 1
#define _ANONYMOUS_STRUCT
#define _ANONYMOUS_UNION
#define DUMMYUNIONNAME
#define DUMMYSTRUCTNAME
typedef uint16_t USHORT, WCHAR;
typedef int16_t SHORT;
typedef int8_t CHAR;
typedef uint64_t ULONGLONG, DWORD64, *PDWORD64;
#include <psdk/guiddef.h>
#include <ddk/ntimage.h>

PVOID RtlPcToFileHeader(PVOID Pc, PVOID *BaseAddress);
PIMAGE_NT_HEADERS RtlImageNtHeader(PVOID BaseAddress);
