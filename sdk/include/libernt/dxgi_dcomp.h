/*
 * PROJECT:     LiberNT
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Private DXGI and DirectComposition surface token contract
 * COPYRIGHT:   Copyright 2026 Ahmed Arif <arif.ing@outlook.com>
 *              Copyright 2026 Earzu Chan <contact@earzuchan.me>
 */

#pragma once

#include <guiddef.h>
#include <windef.h>

typedef struct _LIBERNT_DCOMP_SURFACE_TOKEN
{
    ULONGLONG SurfaceToken;
} LIBERNT_DCOMP_SURFACE_TOKEN;

static const GUID GUID_LiberNTDCompSurfaceToken =
{
    0x6e4b9d12, 0x3c71, 0x4a8e, {0x9d, 0x42, 0x18, 0x73, 0x5c, 0x8b, 0x20, 0x4f}
};
