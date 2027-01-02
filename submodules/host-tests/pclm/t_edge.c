/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Check PCLm page dimensions and the last two samples of every row
 * COPYRIGHT:   Copyright 2027 LiberNT
 */
#include "pclm.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int
MakePage(PRINT_BUFFER *Input, unsigned int Width, unsigned int Height, const char *W, const char *H)
{
    char Header[1024], Commands[96], Trailer[512];
    unsigned int Row, Left;
    int Length = snprintf(Commands, sizeof(Commands), "q %s 0 0 %s 0 0 cm /Im0 Do Q\n", W, H);
    int N = snprintf(Header, sizeof(Header),
        "%%PDF-1.4\n%%\342\343\317\323\n3 0 obj\n<< /Type /Page /Parent 2 0 R /MediaBox [0 0 %s %s] "
        "/Resources << /XObject << /Im0 5 0 R >> >> /Contents 4 0 R >>\nendobj\n"
        "4 0 obj\n<< /Length %d >>\nstream\n%sendstream\nendobj\n"
        "5 0 obj\n<< /Type /XObject /Subtype /Image /Width %u /Height %u "
        "/ColorSpace /DeviceRGB /BitsPerComponent 8 /Filter /RunLengthDecode /Length 6 0 R >>\nstream\n",
        W, H, Length, Commands, Width, Height);
    if (N < 0 || (size_t)N >= sizeof(Header) || !PrintAppend(Input, Header, N))
        return 0;
    for (Row = 0; Row < Height; Row++)
    {
        for (Left = (Width - 1) * 3; Left;)
        {
            unsigned int Run = Left > 128 ? 128 : Left;
            unsigned char White[] = {(unsigned char)(257 - Run), 255};
            if (!PrintAppend(Input, White, 2))
                return 0;
            Left -= Run;
        }
        if (!PrintAppend(Input, "\376\000", 2))
            return 0;
    }
    Length = (int)Input->Length - N + 1;
    N = snprintf(Trailer, sizeof(Trailer),
        "\200\nendstream\nendobj\n6 0 obj\n%d\nendobj\n"
        "2 0 obj\n<< /Type /Pages /Kids [ 3 0 R ] /Count 1 >>\nendobj\n"
        "1 0 obj\n<< /Type /Catalog /Pages 2 0 R >>\nendobj\nxref\n0 7\n0000000000 65535 f \n"
        "0 00000 n \n0 00000 n \n0 00000 n \n0 00000 n \n0 00000 n \n0 00000 n \n"
        "trailer\n<< /Size 7 /Root 1 0 R >>\nstartxref\n0\n%%%%EOF\n", Length);
    return N > 0 && (size_t)N < sizeof(Trailer) && PrintAppend(Input, Trailer, N);
}

static int
CheckPage(PRINT_BUFFER *Output, unsigned int Width, unsigned int Height,
          unsigned int StripHeight)
{
    double PageWidth, PageHeight;
    const char *Text, *Box;
    unsigned int Row = 0;
    if (!PrintAppend(Output, "", 1))
        return 0;
    Text = (const char *)Output->Data;
    Box = strstr(Text, "/MediaBox");
    if (!Box || sscanf(Box, "/MediaBox [ 0 0 %lf %lf ]", &PageWidth, &PageHeight) != 2)
        return 0;
    while (Row < Height)
    {
        unsigned int W, H, Y;
        const unsigned char *Data;
        Text = strstr(Text, "/Width ");
        if (!Text || sscanf(Text, "/Width %u /ColorSpace /DeviceGray /Height %u", &W, &H) != 2 ||
            W != Width || H != (Height - Row < StripHeight ? Height - Row : StripHeight))
            return 0;
        Text = strstr(Text, "\nstream\n");
        if (!Text)
            return 0;
        Data = (const unsigned char *)Text + 8;
        for (Y = 0; Y < H; Y++)
        {
            unsigned int X = 0;
            while (X < W)
            {
                unsigned int Run;
                if (Output->Data + Output->Length - Data < 2 || Data[0] <= 128)
                    return 0;
                Run = 257 - Data[0];
                if (Run > W - X || (X < W - 2 ? Data[1] != 255 || Run > W - 2 - X : Data[1] != 0))
                    return 0;
                Data += 2;
                X += Run;
            }
        }
        if (Data >= Output->Data + Output->Length || *Data != 128)
            return 0;
        Text = (const char *)Data + 1;
        Row += H;
    }
    return PageWidth == Width * 12 / 100.0 && PageHeight == Height * 12 / 100.0;
}

int main(void)
{
    static const struct { unsigned int Width, Height; const char *W, *H; } Pages[] =
    {
        {2480, 3508, "595.20", "841.92"},
        {2550, 3300, "612.00", "792.00"},
        {2550, 4200, "612.00", "1008.00"}
    };
    unsigned int I, Strip, Failures = 0;
    for (I = 0; I < sizeof(Pages) / sizeof(Pages[0]); I++)
    {
        PRINT_BUFFER Input = {0};
        if (!MakePage(&Input, Pages[I].Width, Pages[I].Height, Pages[I].W, Pages[I].H))
            return 2;
        for (Strip = 64; Strip <= 128; Strip *= 2)
        {
            PRINT_BUFFER Output = {0};
            int Ok = PclmConvert(&Input, &Output, Strip) &&
                     CheckPage(&Output, Pages[I].Width * 2, Pages[I].Height * 2, Strip);
            printf("%ux%u strip %u: %s\n", Pages[I].Width, Pages[I].Height, Strip, Ok ? "ok" : "failed");
            Failures += !Ok;
            free(Output.Data);
        }
        free(Input.Data);
    }
    return Failures != 0;
}
