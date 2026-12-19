/*
 * PROJECT:     LiberNT Boot Loader
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Linear GOP mode on the Tegra display controller scanout behind a Blt-only firmware GOP
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <blefi.h>
#include <drivers/tegradc.h>

typedef struct _TEGRA_FB
{
    EFI_GRAPHICS_OUTPUT_MODE_INFORMATION Info;
    ULONG Base;
    ULONG Size;
    ULONG Stride;
    volatile ULONG* Pixels;
} TEGRA_FB, *PTEGRA_FB;

BOOLEAN
TegraFbHasNvidiaResources(
    _In_ const VOID* Rsdp);

BOOLEAN
TegraFbDecodeWindow(
    _In_ const TEGRA_DC_WINDOW* Window,
    _Out_ PTEGRA_FB Fb);

EFI_STATUS
TegraFbBlt(
    _In_ PTEGRA_FB Fb,
    _Inout_opt_ EFI_GRAPHICS_OUTPUT_BLT_PIXEL* BltBuffer,
    _In_ EFI_GRAPHICS_OUTPUT_BLT_OPERATION Operation,
    _In_ UINTN SourceX,
    _In_ UINTN SourceY,
    _In_ UINTN DestinationX,
    _In_ UINTN DestinationY,
    _In_ UINTN Width,
    _In_ UINTN Height,
    _In_ UINTN Delta);
