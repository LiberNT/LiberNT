/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Minimal host definitions for the self-contained NetAdapterCx frame-layout parser
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <stddef.h>
#include <stdint.h>

typedef uint8_t UINT8;
typedef uint16_t UINT16;
typedef uint32_t UINT32;
typedef uint8_t UCHAR;
typedef uint8_t BOOLEAN;
typedef size_t SIZE_T;
typedef const char *PCSTR;

#define NETCX_ADAPTER_2
#define WINAPI_FAMILY_PARTITION(Partitions) 1
#define WINAPI_PARTITION_DESKTOP 1
#define WINAPI_PARTITION_SYSTEM 1
#define EXTERN_C_START extern "C" {
#define EXTERN_C_END }
#define C_ASSERT(Expression) static_assert(Expression, #Expression)
#define UNREFERENCED_PARAMETER(Parameter) (void)sizeof(Parameter)
#define UNALIGNED
#define __cdecl
#define _In_
#define _Inout_
#define _Use_decl_annotations_
