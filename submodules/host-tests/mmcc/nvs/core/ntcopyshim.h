/*
 * PROJECT:     LiberNT host-native tests
 * FILE:        submodules/host-tests/mmcc/nvs/core/ntcopyshim.h
 * PURPOSE:     Let the cached copy interfaces reach the memory of the simulated machine
 *
 * SPDX-FileCopyrightText: 2026 Ahmed ARIF
 * SPDX-License-Identifier: GPL-3.0-only
 */

#pragma once

#include <cc/api/ccnt.h>

VOID CcmmHostCopy(PVOID To, const VOID *From, SIZE_T Length);
VOID CcmmHostZero(PVOID To, SIZE_T Length);

#undef RtlCopyMemory
#undef RtlZeroMemory
#define RtlCopyMemory(d, s, l) CcmmHostCopy((d), (s), (l))
#define RtlZeroMemory(d, l) CcmmHostZero((d), (l))
