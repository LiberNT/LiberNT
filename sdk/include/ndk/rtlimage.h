/*
 * PROJECT:     LiberNT Native Development Kit
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Expose the existing image-header declaration independently of process/MM types
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */
#pragma once
#include <umtypes.h>
#if defined(_MSC_VER) && !defined(NTOS_MODE_USER)
#include <ntimage.h>
#endif

#ifdef __cplusplus
extern "C" {
#endif

NTSYSAPI
PIMAGE_NT_HEADERS
NTAPI
RtlImageNtHeader(
    _In_ PVOID BaseAddress);

#ifdef __cplusplus
}
#endif
