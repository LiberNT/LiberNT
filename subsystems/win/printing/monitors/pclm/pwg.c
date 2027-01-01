/*
 * PROJECT:     LiberNT printing
 * LICENSE:     GPL-2.0-or-later
 * PURPOSE:     PWG 5102.4-2012, 300 dpi sGray and sRGB
 */
#include "pwg.h"
#include "raster.h"
#include <stdlib.h>
#include <string.h>

typedef struct
{
    unsigned int Mask, Width, Height, PointsX, PointsY;
    const char *Name;
} PWG_PAPER;

static const PWG_PAPER Papers[] =
{
    {PWG_A4, 2480, 3508, 595, 842, "iso_a4_210x297mm"},
    {PWG_LETTER, 2550, 3300, 612, 792, "na_letter_8.5x11in"},
    {PWG_LEGAL, 2550, 4200, 612, 1008, "na_legal_8.5x14in"}
};

typedef struct
{
    PRINT_BUFFER *Out;
    PWG_PROFILE *Profile;
    size_t Headers[RASTER_MAX_PAGES];
    unsigned int Count;
    unsigned char Row[RASTER_MAX_SIDE * 3];
} PWG_JOB;

static void
Put32(unsigned char *Dest, unsigned int Value)
{
    Dest[0] = (unsigned char)(Value >> 24);
    Dest[1] = (unsigned char)(Value >> 16);
    Dest[2] = (unsigned char)(Value >> 8);
    Dest[3] = (unsigned char)Value;
}

static int
Header(PWG_JOB *Job, const PWG_PAPER *Paper, int FlipX, int FlipY)
{
    unsigned char H[1796] = "PwgRaster";
    unsigned int C = Job->Profile->Channels;
    /* PWG 5102.4 table 1. All multibyte fields are big endian. */
    Put32(H + 272, Job->Profile->Sides != PWG_SIMPLEX);
    Put32(H + 276, 300);
    Put32(H + 280, 300);
    Put32(H + 340, 1);
    Put32(H + 352, Paper->PointsX);
    Put32(H + 356, Paper->PointsY);
    Put32(H + 368, Job->Profile->Sides == PWG_SHORT);
    Put32(H + 372, Paper->Width);
    Put32(H + 376, Paper->Height);
    Put32(H + 384, 8);
    Put32(H + 388, C * 8);
    Put32(H + 392, C * Paper->Width);
    Put32(H + 400, C == 1 ? 18 : 19);
    Put32(H + 420, C);
    Put32(H + 456, FlipX ? ~0u : 1);
    Put32(H + 460, FlipY ? ~0u : 1);
    memcpy(H + 1732, Paper->Name, strlen(Paper->Name));
    Job->Headers[Job->Count++] = Job->Out->Length;
    return PrintAppend(Job->Out, H, sizeof(H));
}

/* Encode complete pixels. A zero row repeat byte represents one row. */
static int
PackRow(PRINT_BUFFER *Out, const unsigned char *P, unsigned int Width, unsigned int C)
{
    unsigned char Tag = 0;
    if (!PrintAppend(Out, &Tag, 1))
        return 0;
    while (Width)
    {
        size_t N = 1, Bytes;
        while (N < Width && N < 128 && !memcmp(P, P + N * C, C))
            ++N;
        if (N > 1)
        {
            Tag = (unsigned char)(N - 1);
            Bytes = C;
        }
        else
        {
            while (N < Width && N < 128 &&
                   (N + 1 == Width || memcmp(P + N * C, P + (N + 1) * C, C) != 0))
                ++N;
            Tag = (unsigned char)(1 - N);
            Bytes = C * N;
        }
        if (!PrintAppend(Out, &Tag, 1) || !PrintAppend(Out, P, Bytes))
            return 0;
        P += N * C;
        Width -= N;
    }
    return 1;
}

static void
Reverse(unsigned char *Begin, unsigned char *End)
{
    while (Begin < End)
    {
        unsigned char Tmp = *Begin;
        *Begin++ = *--End;
        *End = Tmp;
    }
}

static int
WriteRasterPage(void *Context, unsigned int Page, unsigned int W, unsigned int H,
                RASTER_CURSOR *Rows)
{
    PWG_JOB *Job = Context;
    PWG_PROFILE *Profile = Job->Profile;
    const PWG_PAPER *Paper = NULL;
    size_t X, Y, I;
    int Landscape = W > H, FlipX = 0, FlipY = 0;
    size_t Start;
    for (I = 0; I < sizeof(Papers) / sizeof(Papers[0]); ++I)
        if (Papers[I].Width == (Landscape ? H : W) &&
            Papers[I].Height == (Landscape ? W : H))
            Paper = &Papers[I];
    if (!Paper || !(Profile->MediaMask & Paper->Mask) ||
        (Profile->Media && Profile->Media != Paper->Name))
        return 0;
    Profile->Media = Paper->Name;

    /* Table 9. Apply the native back-side transform after clockwise rotation. */
    if ((Page & 1) && Profile->Sides != PWG_SIMPLEX)
    {
        int Short = Profile->Sides == PWG_SHORT;
        if (Profile->Back == PWG_FLIPPED)
        {
            FlipX = Short;
            FlipY = !Short;
        }
        else if (Profile->Back == (Short ? PWG_MANUAL_TUMBLE : PWG_ROTATED))
            FlipX = FlipY = 1;
    }
    if (!Header(Job, Paper, FlipX, FlipY))
        return 0;
    Start = Job->Out->Length;
    for (Y = 0; Y < Paper->Height; ++Y)
    {
        size_t Offset = Job->Out->Length;
        if (!Landscape && !RasterRead(&Rows[FlipY ? H - 1 - Y : Y], Job->Row, W * 3))
            return 0;
        for (X = 0; X < Paper->Width; ++X)
        {
            unsigned char *Pixel = Job->Row + X * 3;
            if (Landscape)
            {
                if (!RasterRead(&Rows[FlipX ? X : H - 1 - X], Pixel, 3))
                    return 0;
            }
            else if (FlipX && X < W / 2)
            {
                unsigned char Tmp[3], *Other = Job->Row + (W - 1 - X) * 3;
                memcpy(Tmp, Pixel, 3);
                memcpy(Pixel, Other, 3);
                memcpy(Other, Tmp, 3);
            }
            if (Profile->Channels == 1)
                Job->Row[X] = (unsigned char)((77 * Pixel[0] + 150 * Pixel[1] + 29 * Pixel[2] + 128) >> 8);
        }
        if (!PackRow(Job->Out, Job->Row, Paper->Width, Profile->Channels))
            return 0;
        /* Landscape cursors advance left to right. Reverse compressed row order
         * in place for a reversed feed without buffering a second page. */
        if (Landscape && FlipY)
            Reverse(Job->Out->Data + Offset, Job->Out->Data + Job->Out->Length);
    }
    if (Landscape && FlipY)
        Reverse(Job->Out->Data + Start, Job->Out->Data + Job->Out->Length);
    return 1;
}

int
PwgConvert(const PRINT_BUFFER *Input, PRINT_BUFFER *Output, PWG_PROFILE *Profile)
{
    PWG_JOB *Job;
    unsigned int I;
    int Ok;
    Profile->Media = NULL;
    if (Output->Length || (Profile->Channels != 1 && Profile->Channels != 3) ||
        Profile->Sides > PWG_SHORT || Profile->Back > PWG_MANUAL_TUMBLE)
        return 0;
    Job = calloc(1, sizeof(*Job));
    if (!Job)
        return 0;
    Job->Out = Output;
    Job->Profile = Profile;
    Ok = PrintAppend(Output, "RaS2", 4) && RasterVisit(Input, WriteRasterPage, Job);
    if (Ok)
    {
        for (I = 0; I < Job->Count; ++I)
            Put32(Output->Data + Job->Headers[I] + 452, Job->Count);
    }
    else
    {
        Profile->Media = NULL;
        Output->Length = 0;
    }
    free(Job);
    return Ok;
}
