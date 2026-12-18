/*
 * PROJECT:     LiberNT Boot Loader
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Linear GOP mode on the Tegra display controller scanout behind a Blt-only firmware GOP
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <blefi.h>

#define TEGRA_DC_COLOR_DEPTH_B8G8R8A8   12
#define TEGRA_DC_WIN_ENABLE             0x40000000
#define TEGRA_DC_DDA_UNITY              0x1000
#define TEGRA_DC_SIZE_MASK              0x1FFF
#define TEGRA_DC_PRESCALED_WIDTH_MASK   0x7FFF
#define TEGRA_DC_LINE_STRIDE_MASK       0xFFFF

typedef struct _TEGRA_DC_WINDOW
{
    ULONG DisplayActive;
    ULONG Options;
    ULONG ByteSwap;
    ULONG ColorDepth;
    ULONG Position;
    ULONG Size;
    ULONG PrescaledSize;
    ULONG DdaIncrement;
    ULONG LineStride;
    ULONG StartAddress;
    ULONG HorizontalOffset;
    ULONG VerticalOffset;
} TEGRA_DC_WINDOW, *PTEGRA_DC_WINDOW;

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
