/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Tests for the image encoder parameter lists
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <stdlib.h>
#include <objbase.h>
#include <initguid.h>
#include <gdiplus.h>

struct expected_parameter
{
    const GUID *Guid;
    ULONG Type;
    ULONG Count;
    const LONG *Values;
};

static const LONG Transformations[] = { 13, 14, 15, 16, 17 };
static const LONG Quality[] = { 0, 100 };
static const LONG MultiFrame[] = { 18 };
static const LONG Compressions[] = { 2, 3, 5, 4, 6 };
static const LONG Depths[] = { 1, 4, 8, 24, 32 };
static const LONG Cmyk[] = { 1 };

static const struct expected_parameter Jpeg[] =
{
    { &EncoderTransformation, EncoderParameterValueTypeLong, 5, Transformations },
    { &EncoderQuality, EncoderParameterValueTypeLongRange, 1, Quality },
    { &EncoderLuminanceTable, EncoderParameterValueTypeShort, 0, NULL },
    { &EncoderChrominanceTable, EncoderParameterValueTypeShort, 0, NULL },
    { &EncoderImageItems, EncoderParameterValueTypePointer, 0, NULL },
};
static const struct expected_parameter Gif[] =
{
    { &EncoderImageItems, EncoderParameterValueTypePointer, 0, NULL },
    { &EncoderSaveFlag, EncoderParameterValueTypeLong, 1, MultiFrame },
};
static const struct expected_parameter Tiff[] =
{
    { &EncoderCompression, EncoderParameterValueTypeLong, 5, Compressions },
    { &EncoderColorDepth, EncoderParameterValueTypeLong, 5, Depths },
    { &EncoderSaveFlag, EncoderParameterValueTypeLong, 1, MultiFrame },
    { &EncoderSaveAsCMYK, EncoderParameterValueTypeLong, 1, Cmyk },
};
static const struct expected_parameter Png[] =
{
    { &EncoderImageItems, EncoderParameterValueTypePointer, 0, NULL },
};

static const CLSID *FindEncoder(ImageCodecInfo *Codecs, UINT Count, const GUID *Format)
{
    UINT i;

    for (i = 0; i < Count; i++)
    {
        if (IsEqualGUID(&Codecs[i].FormatID, Format))
            return &Codecs[i].Clsid;
    }
    return NULL;
}

static VOID CheckList(PCSTR What, GpImage *Image, const CLSID *Clsid, const struct expected_parameter *Expected,
                      UINT ExpectedCount)
{
    UINT Size = 0x77, Needed, i, Bytes;
    EncoderParameters *List;
    BYTE *Next;
    GpStatus Status;

    Needed = FIELD_OFFSET(EncoderParameters, Parameter[ExpectedCount]);
    for (i = 0; i < ExpectedCount; i++)
        Needed += Expected[i].Count * (Expected[i].Type == EncoderParameterValueTypeLongRange ? 8 : 4);
    Needed = (Needed + sizeof(void *) - 1) & ~(UINT)(sizeof(void *) - 1);
    Status = GdipGetEncoderParameterListSize(Image, Clsid, &Size);
    ok(Status == Ok && Size == Needed, "%s: size %d %u, %u expected\n", What, Status, Size, Needed);
    if (Status != Ok)
        return;
    List = malloc(Size + 16);
    ok(List != NULL, "%s: no memory\n", What);
    if (!List)
        return;
    memset(List, 0xcc, Size + 16);
    ok(GdipGetEncoderParameterList(Image, Clsid, Size - 1, List) == InvalidParameter, "%s: short buffer\n", What);
    ok(GdipGetEncoderParameterList(Image, Clsid, Size + 8, List) == InvalidParameter, "%s: long buffer\n", What);
    Status = GdipGetEncoderParameterList(Image, Clsid, Size, List);
    ok(Status == Ok && List->Count == ExpectedCount, "%s: list %d %u\n", What, Status, List->Count);
    if (Status == Ok && List->Count == ExpectedCount)
    {
        Next = (BYTE *)&List->Parameter[ExpectedCount];
        for (i = 0; i < ExpectedCount; i++)
        {
            EncoderParameter *Parameter = &List->Parameter[i];

            Bytes = Expected[i].Count * (Expected[i].Type == EncoderParameterValueTypeLongRange ? 8 : 4);
            ok(IsEqualGUID(&Parameter->Guid, Expected[i].Guid) && Parameter->Type == Expected[i].Type &&
               Parameter->NumberOfValues == Expected[i].Count, "%s %u: %lx type %lu count %lu\n", What, i,
               Parameter->Guid.Data1, Parameter->Type, Parameter->NumberOfValues);
            if (!Expected[i].Count)
            {
                ok(Parameter->Value == NULL, "%s %u: value %p\n", What, i, Parameter->Value);
                continue;
            }
            ok(Parameter->Value == Next && !memcmp(Parameter->Value, Expected[i].Values, Bytes),
               "%s %u: value at %Id\n", What, i, (BYTE *)Parameter->Value - (BYTE *)List);
            Next += Bytes;
        }
    }
    ok(GdipGetEncoderParameterList(Image, Clsid, Size, NULL) == InvalidParameter, "%s: no buffer\n", What);
    ok(GdipGetEncoderParameterListSize(Image, Clsid, NULL) == InvalidParameter, "%s: no size\n", What);
    free(List);
}

START_TEST(EncoderParameters)
{
    struct GdiplusStartupInput Input = { 1 };
    ImageCodecInfo *Codecs;
    GpBitmap *Rgb, *Mono;
    CLSID Unknown = { 0x12345678 };
    const CLSID *Bmp, *JpegClsid;
    EncoderParameters List;
    ULONG_PTR Token;
    UINT Count = 0, Size = 0;

    ok(GdiplusStartup(&Token, &Input, NULL) == Ok, "GdiplusStartup failed\n");
    GdipGetImageEncodersSize(&Count, &Size);
    Codecs = malloc(Size);
    ok(Codecs != NULL, "no memory\n");
    if (!Codecs)
        return;
    GdipGetImageEncoders(Count, Size, Codecs);
    GdipCreateBitmapFromScan0(8, 8, 0, PixelFormat24bppRGB, NULL, &Rgb);
    GdipCreateBitmapFromScan0(8, 8, 0, PixelFormat1bppIndexed, NULL, &Mono);

    JpegClsid = FindEncoder(Codecs, Count, &ImageFormatJPEG);
    CheckList("JPEG", (GpImage *)Rgb, JpegClsid, Jpeg, ARRAYSIZE(Jpeg));
    CheckList("JPEG 1bpp", (GpImage *)Mono, JpegClsid, Jpeg, ARRAYSIZE(Jpeg));
    CheckList("GIF", (GpImage *)Rgb, FindEncoder(Codecs, Count, &ImageFormatGIF), Gif, ARRAYSIZE(Gif));
    CheckList("TIFF", (GpImage *)Rgb, FindEncoder(Codecs, Count, &ImageFormatTIFF), Tiff, ARRAYSIZE(Tiff));
    CheckList("TIFF 1bpp", (GpImage *)Mono, FindEncoder(Codecs, Count, &ImageFormatTIFF), Tiff, ARRAYSIZE(Tiff));
    CheckList("PNG", (GpImage *)Rgb, FindEncoder(Codecs, Count, &ImageFormatPNG), Png, ARRAYSIZE(Png));

    Bmp = FindEncoder(Codecs, Count, &ImageFormatBMP);
    Size = 0x77;
    ok(GdipGetEncoderParameterListSize((GpImage *)Rgb, Bmp, &Size) == NotImplemented && Size == 0, "BMP size %u\n", Size);
    ok(GdipGetEncoderParameterList((GpImage *)Rgb, Bmp, 64, &List) == NotImplemented, "BMP list\n");
    Size = 0x77;
    ok(GdipGetEncoderParameterListSize((GpImage *)Rgb, &Unknown, &Size) == FileNotFound && Size == 0x77,
       "unknown encoder size %u\n", Size);
    ok(GdipGetEncoderParameterList((GpImage *)Rgb, &Unknown, 64, &List) == FileNotFound, "unknown encoder list\n");
    ok(GdipGetEncoderParameterListSize(NULL, JpegClsid, &Size) == InvalidParameter, "no image\n");
    ok(GdipGetEncoderParameterListSize((GpImage *)Rgb, NULL, &Size) == InvalidParameter, "no encoder\n");
    ok(GdipGetEncoderParameterList(NULL, JpegClsid, 200, &List) == InvalidParameter, "list without image\n");

    GdipDisposeImage((GpImage *)Rgb);
    GdipDisposeImage((GpImage *)Mono);
    free(Codecs);
    GdiplusShutdown(Token);
}
