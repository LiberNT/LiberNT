/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The boot logo and the format of its bitmap
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

/* The kernel cannot include wingdi.h, which declares these two */
typedef struct tagRGBQUAD
{
    UCHAR rgbBlue, rgbGreen, rgbRed, rgbReserved;
} RGBQUAD, *LPRGBQUAD;

typedef struct tagBITMAPINFOHEADER
{
    ULONG biSize;
    LONG biWidth, biHeight;
    USHORT biPlanes, biBitCount;
    ULONG biCompression, biSizeImage;
    LONG biXPelsPerMeter, biYPelsPerMeter;
    ULONG biClrUsed, biClrImportant;
} BITMAPINFOHEADER, *PBITMAPINFOHEADER;

C_ASSERT(sizeof(RGBQUAD) == 4);
C_ASSERT(sizeof(BITMAPINFOHEADER) == 40);

CODE_SEG("INIT")
VOID
NTAPI
InbvShowBootLogo(VOID);

/* The system is up. The logo keeps turning until a display driver takes the screen. */
CODE_SEG("INIT")
VOID
NTAPI
InbvBootLogoDone(VOID);
