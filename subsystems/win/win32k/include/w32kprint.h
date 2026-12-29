/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Private printer DC request shared by GDI32Full and Win32kFull
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

/*
 * DriverInfo points to the pointer-free prefix of the WDK GDIINFO returned by
 * DrvEnablePDEV. This prefix has the same representation in WoW64.
 */
#define W32K_PRINTER_INFO_SIZE (FIELD_OFFSET(GDIINFO, cyHTPat) + sizeof(ULONG))
#define W32K_OPEN_DC_PRINTER      0x00010000UL
#define W32K_OPEN_DC_PRINTER_INFO 0x00010001UL
#define W32K_QUERY_DC_PRINTER_SURFACE 0x00010002UL
#define W32K_PREPARE_DC_PRINTER_RESET 0x00010003UL
#define W32K_QUERY_DC_RESET_SURFACE   0x00010004UL
#define W32K_COMMIT_DC_PRINTER_RESET  0x00010005UL
#define W32K_CANCEL_DC_PRINTER_RESET  0x00010006UL

typedef struct _W32K_PRINTER_SURFACE
{
    ULONGLONG UserBits;
    LONG Width;
    LONG Height;
    LONG Stride;
    ULONG Bytes;
} W32K_PRINTER_SURFACE;

C_ASSERT(sizeof(W32K_PRINTER_SURFACE) == 24);
