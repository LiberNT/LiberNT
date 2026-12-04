/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Environment for the Broadcom H4 Bluetooth controller table tests
 * COPYRIGHT:   Copyright 2026 Matt Coburn <matt@coburntechsolutions.com.au>
 */

#ifndef BCMH4BT_TEST_SHIM_H
#define BCMH4BT_TEST_SHIM_H

#include <stddef.h>
#include <stdint.h>
#include <wchar.h>

#define UNIT_TEST 1

#define _In_

typedef uint8_t UCHAR;
typedef uint16_t USHORT;
typedef uint32_t ULONG;
typedef const wchar_t *PCWSTR;

#define RTL_NUMBER_OF(A)                (sizeof(A) / sizeof((A)[0]))

#endif
