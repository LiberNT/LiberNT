/*
 * PROJECT:     LiberNT Tegra display controller definitions
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Display controller register indices and the decoding of the firmware's window A scanout
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#define TEGRA_DC_A_BASE                 0x54200000
#define TEGRA_DC_SIZE                   0x40000

#define TEGRA_DC_WINDOW_HEADER          0x042
#define TEGRA_DC_WINDOW_A_SELECT        (1u << 4)
#define TEGRA_DC_DISP_ACTIVE            0x409
#define TEGRA_DC_WIN_OPTIONS            0x700
#define TEGRA_DC_WIN_BYTE_SWAP          0x701
#define TEGRA_DC_WIN_COLOR_DEPTH        0x703
#define TEGRA_DC_WIN_POSITION           0x704
#define TEGRA_DC_WIN_SIZE               0x705
#define TEGRA_DC_WIN_PRESCALED_SIZE     0x706
#define TEGRA_DC_WIN_DDA_INCREMENT      0x709
#define TEGRA_DC_WIN_LINE_STRIDE        0x70A
#define TEGRA_DC_WINBUF_START_ADDR      0x800
#define TEGRA_DC_WINBUF_ADDR_H_OFFSET   0x806
#define TEGRA_DC_WINBUF_ADDR_V_OFFSET   0x808

#define TEGRA_DC_COLOR_DEPTH_B8G8R8A8   12
#define TEGRA_DC_WIN_ENABLE             0x40000000
#define TEGRA_DC_DDA_UNITY              0x1000
#define TEGRA_DC_SIZE_MASK              0x1FFF
#define TEGRA_DC_PRESCALED_WIDTH_MASK   0x7FFF
#define TEGRA_DC_LINE_STRIDE_MASK       0xFFFF

#ifndef TEGRA_DC_READ
#define TEGRA_DC_READ(Dc, Register)         (*(volatile ULONG*)&(Dc)[(Register)])
#endif
#ifndef TEGRA_DC_WRITE
#define TEGRA_DC_WRITE(Dc, Register, Value) (*(volatile ULONG*)&(Dc)[(Register)] = (Value))
#endif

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

typedef struct _TEGRA_DC_SCANOUT
{
    ULONG Base;
    ULONG Size;
    ULONG Stride;
    ULONG Width;
    ULONG Height;
} TEGRA_DC_SCANOUT, *PTEGRA_DC_SCANOUT;

/* Dc is the register file as an array of 32-bit words; the caller serializes the banked window registers */
static inline
VOID
TegraDcReadWindowA(
    _In_ volatile ULONG* Dc,
    _Out_ PTEGRA_DC_WINDOW Window)
{
    ULONG Header = TEGRA_DC_READ(Dc, TEGRA_DC_WINDOW_HEADER);

    TEGRA_DC_WRITE(Dc, TEGRA_DC_WINDOW_HEADER, TEGRA_DC_WINDOW_A_SELECT);

    Window->DisplayActive = TEGRA_DC_READ(Dc, TEGRA_DC_DISP_ACTIVE);
    Window->Options = TEGRA_DC_READ(Dc, TEGRA_DC_WIN_OPTIONS);
    Window->ByteSwap = TEGRA_DC_READ(Dc, TEGRA_DC_WIN_BYTE_SWAP);
    Window->ColorDepth = TEGRA_DC_READ(Dc, TEGRA_DC_WIN_COLOR_DEPTH);
    Window->Position = TEGRA_DC_READ(Dc, TEGRA_DC_WIN_POSITION);
    Window->Size = TEGRA_DC_READ(Dc, TEGRA_DC_WIN_SIZE);
    Window->PrescaledSize = TEGRA_DC_READ(Dc, TEGRA_DC_WIN_PRESCALED_SIZE);
    Window->DdaIncrement = TEGRA_DC_READ(Dc, TEGRA_DC_WIN_DDA_INCREMENT);
    Window->LineStride = TEGRA_DC_READ(Dc, TEGRA_DC_WIN_LINE_STRIDE);
    Window->StartAddress = TEGRA_DC_READ(Dc, TEGRA_DC_WINBUF_START_ADDR);
    Window->HorizontalOffset = TEGRA_DC_READ(Dc, TEGRA_DC_WINBUF_ADDR_H_OFFSET);
    Window->VerticalOffset = TEGRA_DC_READ(Dc, TEGRA_DC_WINBUF_ADDR_V_OFFSET);

    TEGRA_DC_WRITE(Dc, TEGRA_DC_WINDOW_HEADER, Header);
}

static inline
BOOLEAN
TegraDcDecodeWindow(
    _In_ const TEGRA_DC_WINDOW* Window,
    _Out_ PTEGRA_DC_SCANOUT Scanout)
{
    ULONG Width = Window->Size & TEGRA_DC_SIZE_MASK;
    ULONG Height = (Window->Size >> 16) & TEGRA_DC_SIZE_MASK;
    ULONG Stride = Window->LineStride & TEGRA_DC_LINE_STRIDE_MASK;
    ULONGLONG Size = (ULONGLONG)Stride * Height;

    RtlZeroMemory(Scanout, sizeof(*Scanout));

    if (!(Window->Options & TEGRA_DC_WIN_ENABLE) ||
        Window->ColorDepth != TEGRA_DC_COLOR_DEPTH_B8G8R8A8 ||
        Window->ByteSwap != 0 ||
        Window->Position != 0 ||
        Window->HorizontalOffset != 0 ||
        Window->VerticalOffset != 0 ||
        Window->DdaIncrement != ((TEGRA_DC_DDA_UNITY << 16) | TEGRA_DC_DDA_UNITY) ||
        Width == 0 ||
        Height == 0 ||
        Window->Size != Window->DisplayActive ||
        (Window->PrescaledSize & TEGRA_DC_PRESCALED_WIDTH_MASK) != Width * sizeof(ULONG) ||
        ((Window->PrescaledSize >> 16) & TEGRA_DC_SIZE_MASK) != Height ||
        Stride < Width * sizeof(ULONG) ||
        (Stride % sizeof(ULONG)) != 0 ||
        Window->StartAddress == 0 ||
        (Window->StartAddress % sizeof(ULONG)) != 0 ||
        Size > (ULONGLONG)MAXULONG - Window->StartAddress + 1)
    {
        return FALSE;
    }

    Scanout->Base = Window->StartAddress;
    Scanout->Size = (ULONG)Size;
    Scanout->Stride = Stride;
    Scanout->Width = Width;
    Scanout->Height = Height;
    return TRUE;
}
