/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The column of a run-length bitmap is an unsigned number and never leads outside a row
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "subsystems/win/win32k/gdi/eng/rlecomp.c"
#include <hostrt.h>
#include <stdlib.h>
#include <string.h>

#define WIDTH 16
#define HEIGHT 4

static BYTE *Decode(ULONGLONG Column, const BYTE *Tail, size_t TailSize, ULONG Format)
{
    size_t Records = (size_t)((Column + 254) / 255), Size = Records * 4 + TailSize, i;
    ULONG Stride = Format == BMF_4RLE ? 8 : WIDTH;
    BYTE *Bits = malloc(Size), *Out = calloc(HEIGHT, Stride), *Next = Bits;
    SIZEL Extent = { WIDTH, HEIGHT };

    for (i = 0; i < Records; i++)
    {
        *Next++ = 0;
        *Next++ = RLE_DELTA;
        *Next++ = (BYTE)min(Column, 255);
        *Next++ = 0;
        Column -= min(Column, 255);
    }
    memcpy(Next, Tail, TailSize);
    DecompressBitmap(Extent, Bits, Out, Stride, Format, (ULONG)Size);
    free(Bits);
    return Out;
}

static void Check(const char *Name, ULONGLONG Column, const BYTE *Tail, size_t TailSize, ULONG Format, int Offset, BYTE Value)
{
    int i, Size = HEIGHT * (Format == BMF_4RLE ? 8 : WIDTH);
    BYTE *Out = Decode(Column, Tail, TailSize, Format);

    for (i = 0; i < Size; i++)
        HOST_CHECK_MSG(Out[i] == (i == Offset ? Value : 0), "%s", Name);
    free(Out);
}

int main(void)
{
    static const BYTE Run[] = { 1, 0x77, 0, RLE_END };
    static const BYTE Absolute[] = { 0, 3, 0x77, 0x77, 0x77, 0, 0, RLE_END };
    static const BYTE NextRow[] = { 0, RLE_EOL, 1, 0x77, 0, RLE_END };

    Check("a run at a column", 5, Run, sizeof(Run), BMF_8RLE, 5, 0x77);
    Check("a run at the last column", WIDTH - 1, Run, sizeof(Run), BMF_8RLE, WIDTH - 1, 0x77);
    Check("a run past the row", WIDTH, Run, sizeof(Run), BMF_8RLE, -1, 0);
    Check("literal pixels past the row", WIDTH, Absolute, sizeof(Absolute), BMF_8RLE, -1, 0);
    Check("the row after a long one", 1000, NextRow, sizeof(NextRow), BMF_8RLE, WIDTH, 0x77);
    Check("a run 2^32 columns along", 1ULL << 32, Run, sizeof(Run), BMF_8RLE, 0, 0x77);
    Check("a run 2^32 - 4 columns along", (1ULL << 32) - 4, Run, sizeof(Run), BMF_8RLE, -1, 0);
    Check("literal pixels 2^32 - 4 columns along", (1ULL << 32) - 4, Absolute, sizeof(Absolute), BMF_8RLE, -1, 0);
    Check("a 4 bpp run 2^32 - 4 columns along", (1ULL << 32) - 4, Run, sizeof(Run), BMF_4RLE, -1, 0);
    return HOST_CHECK_DONE();
}
