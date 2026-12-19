/*
 * PROJECT:     LiberNT DriverQuery
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Describe metadata read from local driver images
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#pragma once

typedef struct
{
    BOOL SizesValid;
    ULONGLONG Paged;
    ULONGLONG Code;
    ULONGLONG Bss;
    ULONGLONG Init;
} DRIVER_IMAGE_SIZES;

VOID
GetDriverImageInfo(PCWSTR ConfiguredPath, PWSTR Path, DWORD PathLength,
                   PWSTR Date, DWORD DateLength, DRIVER_IMAGE_SIZES *Sizes);
