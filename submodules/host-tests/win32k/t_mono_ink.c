/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The ink box of a black and white glyph holds its black pixels and nothing around them
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include <wdm.h>
#include <hostcheck.h>
#include <hostrt.h>
#include <string.h>
#include <stdint.h>

typedef int32_t INT;
typedef int BOOL;
typedef uint8_t BYTE;
typedef struct { INT left, top, right, bottom; } RECT;
typedef struct { unsigned int rows, width; int pitch; unsigned char *buffer; } FT_Bitmap;

#include "mono_ink.h"

#define MAX_WIDTH 41
#define MAX_ROWS 6
#define PITCH 8

static VOID Check(const BYTE *Bits, UINT32 Width, UINT32 Rows)
{
    FT_Bitmap Bitmap = { Rows, Width, PITCH, (unsigned char *)Bits };
    RECT Ink = { -1, -1, -1, -1 }, Expected = { MAXLONG, MAXLONG, 0, 0 };
    BOOLEAN Any = FALSE;
    UINT32 X, Y;

    for (Y = 0; Y < Rows; Y++)
    {
        for (X = 0; X < Width; X++)
        {
            if (!(Bits[Y * PITCH + X / 8] & (0x80 >> (X % 8))))
                continue;
            Any = TRUE;
            Expected.left = min(Expected.left, (INT)X);
            Expected.top = min(Expected.top, (INT)Y);
            Expected.right = max(Expected.right, (INT)X + 1);
            Expected.bottom = max(Expected.bottom, (INT)Y + 1);
        }
    }
    HOST_CHECK(!scan_mono_ink(&Bitmap, &Ink) == !Any);
    if (Any)
        HOST_CHECK_MSG(!memcmp(&Ink, &Expected, sizeof(Ink)), "%ux%u: %d,%d-%d,%d instead of %d,%d-%d,%d", Width, Rows,
                       Ink.left, Ink.top, Ink.right, Ink.bottom, Expected.left, Expected.top, Expected.right, Expected.bottom);
}

int main(void)
{
    BYTE Bits[MAX_ROWS * PITCH];
    UINT32 Width, First, Second, Round, Seed = 1, Index;

    /* Every pair of pixels, with the bits behind the last column set: they are no part of the glyph */
    for (Width = 1; Width <= MAX_WIDTH; Width++)
    {
        for (First = 0; First < Width; First++)
        {
            for (Second = 0; Second < Width; Second++)
            {
                memset(Bits, 0, sizeof(Bits));
                for (Index = Width; Index < PITCH * 8; Index++)
                    Bits[3 * PITCH + Index / 8] |= 0x80 >> (Index % 8);
                Check(Bits, Width, MAX_ROWS);
                Bits[1 * PITCH + First / 8] |= 0x80 >> (First % 8);
                Bits[4 * PITCH + Second / 8] |= 0x80 >> (Second % 8);
                Check(Bits, Width, MAX_ROWS);
            }
        }
    }
    for (Round = 0; Round < 2000; Round++)
    {
        for (Index = 0; Index < sizeof(Bits); Index++)
        {
            Seed = Seed * 1103515245 + 12345;
            Bits[Index] = (Seed >> 16) % 5 == 0 ? (BYTE)(Seed >> 20) : 0;
        }
        Check(Bits, 1 + Round % MAX_WIDTH, 1 + Round % MAX_ROWS);
    }
    return HOST_CHECK_DONE();
}
