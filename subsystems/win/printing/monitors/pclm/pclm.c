/*
 * PROJECT:     LiberNT printing
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Convert the fixed 300 dpi LntFile raster layout to monochrome PCLm
 * COPYRIGHT:   Copyright 2026 LiberNT
 */
#include "raster.h"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <zlib.h>

#define MAX_BYTES ((size_t)64 * 1024 * 1024)
#define MAX_PAGES RASTER_MAX_PAGES
#define MAX_SIDE RASTER_MAX_SIDE
#define ROWS 16
#define MAX_OBJECTS (3 + MAX_PAGES * (2 + (MAX_SIDE + ROWS - 1) / ROWS))

typedef struct
{
    const unsigned char *Next, *End;
    unsigned int Width, Height;
    unsigned int Pages[MAX_PAGES], Offsets[MAX_OBJECTS];
    unsigned int Count, Objects;
    const char *Paper;
    unsigned char Pixels[MAX_SIDE * 64 * 3];
    unsigned char Compressed[MAX_SIDE * 64 * 4 + 1];
} RASTER_JOB;

int
PrintAppend(PRINT_BUFFER *Buffer, const void *Data, size_t Size)
{
    if (!Size)
        return 1;
    if (Size > MAX_BYTES - Buffer->Length)
        return 0;
    if (Size + Buffer->Length > Buffer->Capacity)
    {
        size_t Capacity = Buffer->Capacity ? Buffer->Capacity : 4096;
        unsigned char *NewData;
        while (Capacity < Size + Buffer->Length)
            Capacity *= 2;
        NewData = realloc(Buffer->Data, Capacity);
        if (!NewData)
            return 0;
        Buffer->Data = NewData;
        Buffer->Capacity = Capacity;
    }
    memcpy(Buffer->Data + Buffer->Length, Data, Size);
    Buffer->Length += Size;
    return 1;
}

static int
WriteText(PRINT_BUFFER *Out, const char *Format, ...)
{
    char Line[512];
    int Length;
    va_list Args;
    va_start(Args, Format);
    Length = vsnprintf(Line, sizeof(Line), Format, Args);
    va_end(Args);
    return Length > 0 && (size_t)Length < sizeof(Line) && PrintAppend(Out, Line, Length);
}

static int
Take(RASTER_JOB *Job, const char *Text)
{
    size_t Size = strlen(Text);
    if ((size_t)(Job->End - Job->Next) < Size || memcmp(Job->Next, Text, Size) != 0)
        return 0;
    Job->Next += Size;
    return 1;
}

static int
Number(RASTER_JOB *Job, unsigned int *Value)
{
    unsigned int N = 0;
    const unsigned char *Start = Job->Next;
    while (Job->Next < Job->End && *Job->Next >= '0' && *Job->Next <= '9')
    {
        if (N > MAX_BYTES / 10)
            return 0;
        N = N * 10 + *Job->Next++ - '0';
    }
    *Value = N;
    return Job->Next != Start && N <= MAX_BYTES;
}

static int
Expect(RASTER_JOB *Job, unsigned int Value)
{
    unsigned int N;
    return Number(Job, &N) && N == Value;
}

static int
ReadPage(RASTER_JOB *Job)
{
    unsigned int Page = 3 + Job->Count * 4, Length, W, H;
    const unsigned char *Stream;
    if (!Expect(Job, Page) ||
        !Take(Job, " 0 obj\n<< /Type /Page /Parent 2 0 R /MediaBox [0 0 ") ||
        !Number(Job, &W) || !Take(Job, ".") || !Number(Job, &Length) || W > 1100 || Length > 99)
        return 0;
    W = W * 100 + Length;
    if (!Take(Job, " ") || !Number(Job, &H) || !Take(Job, ".") ||
        !Number(Job, &Length) || H > 1100 || Length > 99)
        return 0;
    H = H * 100 + Length;
    if (!Take(Job, "] /Resources << /XObject << /Im0 ") || !Expect(Job, Page + 2) ||
        !Take(Job, " 0 R >> >> /Contents ") || !Expect(Job, Page + 1) ||
        !Take(Job, " 0 R >>\nendobj\n") || !Expect(Job, Page + 1) ||
        !Take(Job, " 0 obj\n<< /Length ") || !Number(Job, &Length) || Length > 96 ||
        !Take(Job, " >>\nstream\n"))
        return 0;
    Stream = Job->Next;
    if (!Take(Job, "q ") || !Expect(Job, W / 100) || !Take(Job, ".") || !Expect(Job, W % 100) ||
        !Take(Job, " 0 0 ") || !Expect(Job, H / 100) || !Take(Job, ".") || !Expect(Job, H % 100) ||
        !Take(Job, " 0 0 cm /Im0 Do Q\n") || (size_t)(Job->Next - Stream) != Length ||
        !Take(Job, "endstream\nendobj\n") || !Expect(Job, Page + 2) ||
        !Take(Job, " 0 obj\n<< /Type /XObject /Subtype /Image /Width ") ||
        !Number(Job, &Job->Width) || !Take(Job, " /Height ") || !Number(Job, &Job->Height) ||
        !Job->Width || !Job->Height || Job->Width > MAX_SIDE || Job->Height > MAX_SIDE ||
        Job->Width * 24 != W || Job->Height * 24 != H)
        return 0;
    return Take(Job, " /ColorSpace /DeviceRGB /BitsPerComponent 8 /Filter /RunLengthDecode /Length ") &&
           Expect(Job, Page + 3) && Take(Job, " 0 R >>\nstream\n");
}

/* A cursor can be copied at a row boundary even within a PDF run. */
int
RasterRead(RASTER_CURSOR *Cursor, unsigned char *Dest, unsigned int Size)
{
    while (Size)
    {
        unsigned int N;
        if (!Cursor->Left)
        {
            unsigned int Tag;
            if (Cursor->Next == Cursor->End || *Cursor->Next == 128)
                return 0;
            Tag = *Cursor->Next++;
            Cursor->Repeat = Tag > 128;
            Cursor->Left = Cursor->Repeat ? 257 - Tag : Tag + 1;
            if ((size_t)(Cursor->End - Cursor->Next) < (Cursor->Repeat ? 1 : Cursor->Left))
                return 0;
        }
        N = Size < Cursor->Left ? Size : Cursor->Left;
        Cursor->Left -= N;
        if (Cursor->Repeat)
        {
            if (Dest)
                memset(Dest, *Cursor->Next, N);
            if (!Cursor->Left)
                ++Cursor->Next;
        }
        else
        {
            if (Dest)
                memcpy(Dest, Cursor->Next, N);
            Cursor->Next += N;
        }
        if (Dest)
            Dest += N;
        Size -= N;
    }
    return 1;
}

static int
DecodeStrip(RASTER_JOB *Job, unsigned int Lines)
{
    unsigned int Pixel, Size = Lines * Job->Width;
    unsigned char *Dest = Job->Pixels;
    const unsigned char *Src;
    RASTER_CURSOR Cursor = {Job->Next, Job->End, 0, 0};
    if (!RasterRead(&Cursor, Dest, Size * 3) || Cursor.Left)
        return 0;
    Job->Next = Cursor.Next;
    for (Pixel = 0, Src = Dest; Pixel < Size; ++Pixel, Src += 3)
        Dest[Pixel] = (unsigned char)((77 * Src[0] + 150 * Src[1] + 29 * Src[2] + 128) >> 8);
    return 1;
}

static int
BeginObject(RASTER_JOB *Job, PRINT_BUFFER *Out, unsigned int Object)
{
    Job->Offsets[Object] = (unsigned int)Out->Length;
    return WriteText(Out, "%u 0 obj\n", Object);
}

static int
WritePage(RASTER_JOB *Job, PRINT_BUFFER *Out)
{
    unsigned int Page = Job->Objects, I, Lines, Y, Top;
    unsigned int W = Job->Width * 24, H = Job->Height * 24;
    unsigned int Strips = (Job->Height + ROWS - 1) / ROWS;
    PRINT_BUFFER Commands = {0};
    int Ok = 0;

    Job->Pages[Job->Count] = Page;
    Job->Objects += 2 + Strips;
    if (!BeginObject(Job, Out, Page) ||
        !WriteText(Out, "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 %u.%02u %u.%02u] "
                   "/Contents %u 0 R /Resources << /XObject <<\n",
                   W / 100, W % 100, H / 100, H % 100, Page + 1))
        return 0;
    for (I = 0; I < Strips; ++I)
    {
        Y = I * ROWS;
        Lines = Job->Height - Y < ROWS ? Job->Height - Y : ROWS;
        Top = (Job->Height - Y - Lines) * 24;
        if (!WriteText(Out, "/Im%u %u 0 R\n", I, Page + 2 + I) ||
            !WriteText(&Commands, "q %u.%02u 0 0 %u.%02u 0 %u.%02u cm /Im%u Do Q\n",
                       W / 100, W % 100, Lines * 24 / 100, Lines * 24 % 100, Top / 100, Top % 100, I))
            goto Done;
    }
    if (!WriteText(Out, ">> >> >>\nendobj\n") || !BeginObject(Job, Out, Page + 1) ||
        !WriteText(Out, "<< /Length %u >>\nstream\n", (unsigned int)Commands.Length) ||
        !PrintAppend(Out, Commands.Data, Commands.Length) || !WriteText(Out, "endstream\nendobj\n"))
        goto Done;
    for (I = 0; I < Strips; ++I)
    {
        uLongf Bytes = sizeof(Job->Compressed);
        Lines = Job->Height - I * ROWS;
        if (Lines > ROWS)
            Lines = ROWS;
        if (!DecodeStrip(Job, Lines) ||
            compress2(Job->Compressed, &Bytes, Job->Pixels, Job->Width * Lines, Z_BEST_SPEED) != Z_OK ||
            !BeginObject(Job, Out, Page + 2 + I) ||
            !WriteText(Out, "<< /Type /XObject /Subtype /Image /Width %u /Height %u "
                       "/ColorSpace /DeviceGray /BitsPerComponent 8 /Filter /FlateDecode /Length %lu >>\nstream\n",
                       Job->Width, Lines, Bytes) ||
            !PrintAppend(Out, Job->Compressed, Bytes) || !WriteText(Out, "\nendstream\nendobj\n"))
            goto Done;
    }
    Ok = 1;
Done:
    free(Commands.Data);
    return Ok;
}

static const char *
PaperName(unsigned int Width, unsigned int Height)
{
    if (Width == 2480 && Height == 3508)
        return "iso_a4_210x297mm";
    if (Width == 2550 && Height == 3300)
        return "na_letter_8.5x11in";
    if (Width == 2550 && Height == 4200)
        return "na_legal_8.5x14in";
    return NULL;
}

static int
WriteTicket(PRINT_BUFFER *Out, const char *Paper, unsigned int StripHeight)
{
    return WriteText(Out, "%%PDF-1.7\n%%PCLm 1.0\n"
                     "%%============= Job Ticket =============\n"
                     "%%  PCLmS-Job-Ticket\n"
                     "%%      job-ticket-version: 0.1\n"
                     "%%      epcl-version: 1.01\n"
                     "%%    JobSection\n"
                     "%%      job-id: 1\n"
                     "%%    MediaHandlingSection\n"
                     "%%      media-size-name: %s\n"
                     "%%      media-type: Stationery\n"
                     "%%      media-source: tray_1\n"
                     "%%      sides: one-sided\n"
                     "%%      output-bin: top_output\n", Paper) &&
           WriteText(Out, "%%    RenderingSection\n"
                     "%%      pclm-compression-method: RLE\n"
                     "%%      strip-height: %u\n"
                     "%%      print-color-mode: monochrome\n"
                     "%%      print-rendering-intent: none\n"
                     "%%      print-quality: 1\n"
                     "%%      printer-resolution: 600\n"
                     "%%      orientation-requested: 0\n"
                     "%%      copies: 1\n"
                     "%%      pclm-raster-back-side: xxx\n"
                     "%%      margins-pre-applied: TRUE\n"
                     "%%  PCLmS-Job-Ticket-End\n", StripHeight);
}

/* Every source pixel becomes two equal samples, so each run can use repeat mode. */
static unsigned int
EncodeRle(RASTER_JOB *Job, unsigned int Width, unsigned int Lines, int *White)
{
    unsigned int X, Y, Repeat, Run, Length = 0;
    *White = 1;
    for (Y = 0; Y < Lines; ++Y)
    {
        const unsigned char *Row = Job->Pixels + (size_t)(Y * Job->Width);
        unsigned int Start = Length;
        for (X = 0; X < Width; X += Run)
        {
            for (Run = 1; Run < 64 && X + Run < Width && Row[X] == Row[X + Run]; ++Run)
                ;
            if (Row[X] != 255)
                *White = 0;
            Job->Compressed[Length++] = (unsigned char)(257 - Run * 2);
            Job->Compressed[Length++] = Row[X];
        }
        Repeat = Length - Start;
        memcpy(Job->Compressed + Length, Job->Compressed + Start, Repeat);
        Length += Repeat;
    }
    Job->Compressed[Length++] = 128;
    return Length;
}

static int
WriteTicketPage(RASTER_JOB *Job, PRINT_BUFFER *Out, unsigned int StripHeight)
{
    const char *Name = PaperName(Job->Width, Job->Height);
    unsigned int Page = Job->Objects, I, Lines, Bytes;
    unsigned int W = (Job->Width * 24 + 50) / 100, H = (Job->Height * 24 + 50) / 100;
    unsigned int Width = W * 25 / 3;
    unsigned int Rows = StripHeight / 2;
    unsigned int Strips = (Job->Height + Rows - 1) / Rows;
    PRINT_BUFFER Commands = {0};
    int White, Ok = 0;

    if (!Name || Width > Job->Width * 2 || Width % 2)
        return 0;
    if (!Job->Count)
    {
        Job->Paper = Name;
        if (!WriteTicket(Out, Name, StripHeight))
            return 0;
    }
    else if (strcmp(Job->Paper, Name) != 0)
        return 0;
    Job->Pages[Job->Count] = Page;
    Job->Objects += 2 + Strips * 2;
    if (!BeginObject(Job, Out, Page) ||
        !WriteText(Out, "<<\n/Type /Page\n/Parent 2 0 R\n/Resources <<\n/XObject <<\n") ||
        !WriteText(&Commands, "0.120000 0 0 0.120000 0 0 cm\n"))
        goto Done;
    for (I = 0; I < Strips; ++I)
    {
        Lines = Job->Height - I * Rows;
        if (Lines > Rows)
            Lines = Rows;
        if (!WriteText(Out, "/Image%u %u 0 R\n", I, Page + 2 + 2 * I) ||
            !WriteText(&Commands, "q\n%u 0 0 %u 0 %u cm\n/Image%u Do Q\n",
                       Width, Lines * 2, 2 * (Job->Height - I * Rows - Lines), I))
            goto Done;
    }
    if (!WriteText(Out, ">>\n>>\n/MediaBox [ 0 0 %u %u ]\n/Contents [ %u 0 R ]\n>>\nendobj\n",
                   W, H, Page + 1) || !BeginObject(Job, Out, Page + 1) ||
        !WriteText(Out, "<<\n/Length %u\n>>\nstream\n", (unsigned int)Commands.Length) ||
        !PrintAppend(Out, Commands.Data, Commands.Length) || !WriteText(Out, "endstream\nendobj\n"))
        goto Done;
    for (I = 0; I < Strips; ++I)
    {
        Lines = Job->Height - I * Rows;
        if (Lines > Rows)
            Lines = Rows;
        if (!DecodeStrip(Job, Lines))
            goto Done;
        Bytes = EncodeRle(Job, Width / 2, Lines, &White);
        if (!BeginObject(Job, Out, Page + 2 + I * 2) ||
            !WriteText(Out, "<<\n/Width %u\n/ColorSpace /DeviceGray\n/Height %u\n"
                       "/Filter /RunLengthDecode\n/Subtype /Image\n/Length %u\n"
                       "/Type /XObject\n/BitsPerComponent 8\n/Name /%sStrip\n>>\nstream\n",
                       Width, Lines * 2, Bytes, White ? "White" : "Color") ||
            !PrintAppend(Out, Job->Compressed, Bytes) || !WriteText(Out, "\nendstream\nendobj\n") ||
            !BeginObject(Job, Out, Page + 3 + I * 2) ||
            !WriteText(Out, "<<\n/Length 14\n>>\nstream\nq /image Do Q\nendstream\nendobj\n"))
            goto Done;
    }
    Ok = 1;
Done:
    free(Commands.Data);
    return Ok;
}

static int
EndImage(RASTER_JOB *Job, const unsigned char *Start)
{
    unsigned int I;
    if (!Take(Job, "\200"))
        return 0;
    I = (unsigned int)(Job->Next - Start);
    return Take(Job, "\nendstream\nendobj\n") && Expect(Job, 6 + Job->Count * 4) &&
         Take(Job, " 0 obj\n") && Expect(Job, I) && Take(Job, "\nendobj\n");
}

static int
Finish(RASTER_JOB *Job, PRINT_BUFFER *Out)
{
    unsigned int I, Xref, Objects = 3 + 4 * Job->Count;
    if (!Job->Count || !Take(Job, " 0 obj\n<< /Type /Pages /Kids [") ||
        (Out && (!BeginObject(Job, Out, 2) || !WriteText(Out, "<< /Type /Pages /Kids ["))))
        return 0;
    for (I = 0; I < Job->Count; ++I)
        if (!Take(Job, " ") || !Expect(Job, 3 + 4 * I) || !Take(Job, " 0 R") ||
            (Out && !WriteText(Out, " %u 0 R", Job->Pages[I])))
            return 0;
    if (!Take(Job, " ] /Count ") || !Expect(Job, Job->Count) ||
        !Take(Job, " >>\nendobj\n1 0 obj\n<< /Type /Catalog /Pages 2 0 R >>\nendobj\nxref\n0 ") ||
        !Expect(Job, Objects) || !Take(Job, "\n0000000000 65535 f \n"))
        return 0;
    for (I = 1; I < Objects; ++I)
        if (!Number(Job, &Xref) || !Take(Job, " 00000 n \n"))
            return 0;
    if (!Take(Job, "trailer\n<< /Size ") || !Expect(Job, Objects) ||
        !Take(Job, " /Root 1 0 R >>\nstartxref\n") || !Number(Job, &Xref) ||
        !Take(Job, "\n%%EOF\n") || Job->Next != Job->End)
        return 0;
    if (!Out)
        return 1;
    if (!WriteText(Out, " ] /Count %u >>\nendobj\n", Job->Count) || !BeginObject(Job, Out, 1) ||
        !WriteText(Out, "<< /Type /Catalog /Pages 2 0 R >>\nendobj\n"))
        return 0;
    Xref = (unsigned int)Out->Length;
    if (!WriteText(Out, "xref\n0 %u\n0000000000 65535 f \n", Job->Objects))
        return 0;
    for (I = 1; I < Job->Objects; ++I)
        if (!WriteText(Out, "%010u 00000 n \n", Job->Offsets[I]))
            return 0;
    return WriteText(Out, "trailer\n<< /Size %u /Root 1 0 R >>\nstartxref\n%u\n%%%%EOF\n", Job->Objects, Xref);
}

int
PclmConvert(const PRINT_BUFFER *Input, PRINT_BUFFER *Output, unsigned int StripHeight)
{
    RASTER_JOB *Job;
    int Ok = 0;
    if (!Input->Length || Output->Length || (StripHeight && StripHeight != 64 && StripHeight != 128))
        return 0;
    Job = calloc(1, sizeof(*Job));
    if (!Job)
        return 0;
    Job->Next = Input->Data;
    Job->End = Job->Next + Input->Length;
    Job->Objects = 3;
    if (!Take(Job, "%PDF-1.4\n%\342\343\317\323\n") ||
        (!StripHeight && !WriteText(Output, "%%PDF-1.3\n%%PCLm 1.0\n")))
        goto Done;
    while (Job->End - Job->Next >= 2 && memcmp(Job->Next, "2 ", 2) != 0)
    {
        const unsigned char *Start;
        if (Job->Count == MAX_PAGES || !ReadPage(Job))
            goto Done;
        Start = Job->Next;
        if (!(StripHeight ? WriteTicketPage(Job, Output, StripHeight) : WritePage(Job, Output)) ||
            !EndImage(Job, Start))
            goto Done;
        ++Job->Count;
    }
    Ok = Expect(Job, 2) && Finish(Job, Output);
Done:
    if (!Ok)
        Output->Length = 0;
    free(Job);
    return Ok;
}

int
RasterVisit(const PRINT_BUFFER *Input, RASTER_PAGE_FN Page, void *Context)
{
    RASTER_JOB *Job;
    RASTER_CURSOR *Rows;
    int Ok = 0;
    if (!Input->Length || Input->Length > MAX_BYTES)
        return 0;
    Job = calloc(1, sizeof(*Job));
    Rows = malloc(MAX_SIDE * sizeof(*Rows));
    if (!Job || !Rows)
        goto Done;
    Job->Next = Input->Data;
    Job->End = Job->Next + Input->Length;
    if (!Take(Job, "%PDF-1.4\n%\342\343\317\323\n"))
        goto Done;
    while (Job->End - Job->Next >= 2 && memcmp(Job->Next, "2 ", 2) != 0)
    {
        unsigned int Y;
        RASTER_CURSOR Cursor = {0};
        const unsigned char *Start;
        if (Job->Count == MAX_PAGES || !ReadPage(Job))
            goto Done;
        Start = Cursor.Next = Job->Next;
        Cursor.End = Job->End;
        for (Y = 0; Y < Job->Height; ++Y)
        {
            Rows[Y] = Cursor;
            if (!RasterRead(&Cursor, NULL, 3 * Job->Width))
                goto Done;
        }
        Job->Next = Cursor.Next;
        if (Cursor.Left || !EndImage(Job, Start) ||
            !Page(Context, Job->Count, Job->Width, Job->Height, Rows))
            goto Done;
        ++Job->Count;
    }
    Ok = Expect(Job, 2) && Finish(Job, NULL);
Done:
    free(Rows);
    free(Job);
    return Ok;
}
