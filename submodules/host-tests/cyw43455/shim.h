/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Environment for the CYW43xx firmware selection tests
 * COPYRIGHT:   Copyright 2026 Matt Coburn <matt@coburntechsolutions.com.au>
 */

#ifndef CYW43455_TEST_SHIM_H
#define CYW43455_TEST_SHIM_H

#include <assert.h>
#include <stddef.h>
#include <stdint.h>
#include <wchar.h>

#define UNIT_TEST 1

#define _In_
#define _In_z_
#define _In_reads_bytes_opt_(size)
#define _Out_
#define _Out_writes_z_(size)
#define _Outptr_

#define TRUE 1
#define FALSE 0
#define UNICODE_NULL L'\0'
#define NOTHING

typedef char CHAR;
typedef uint8_t UCHAR, *PUCHAR, BOOLEAN, *PBOOLEAN;
typedef uint32_t ULONG, *PULONG;
typedef int32_t NTSTATUS;
typedef wchar_t WCHAR, *PWSTR;
typedef const wchar_t *PCWSTR;

#define STATUS_SUCCESS                  ((NTSTATUS)0x00000000)
#define STATUS_INVALID_PARAMETER        ((NTSTATUS)0xC000000D)
#define STATUS_BUFFER_TOO_SMALL         ((NTSTATUS)0xC0000023)
#define STATUS_OBJECT_NAME_INVALID      ((NTSTATUS)0xC0000033)
#define STATUS_OBJECT_NAME_NOT_FOUND    ((NTSTATUS)0xC0000034)
#define STATUS_DEVICE_DATA_ERROR        ((NTSTATUS)0xC000009C)
#define STATUS_NOT_FOUND                ((NTSTATUS)0xC0000225)
#define NT_SUCCESS(Status)              ((NTSTATUS)(Status) >= 0)

#define ASSERT(Expression)              assert(Expression)
#define RTL_NUMBER_OF(A)                (sizeof(A) / sizeof((A)[0]))

#endif
