/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Tests for the stream position a decoder is looked up at and for malformed BMP headers
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define COBJMACROS
#include <apitest.h>
#include <windows.h>
#include <objbase.h>
#include <wincodec.h>

#define BMP_SIZE 58
#define HEADER_ROOM (sizeof(BITMAPFILEHEADER) + sizeof(BITMAPV5HEADER) + 1024 + 64)

static IWICImagingFactory *Factory;

static void FillBmp(BYTE *Data, LONG Width)
{
    BITMAPFILEHEADER *File = (BITMAPFILEHEADER *)Data;
    BITMAPINFOHEADER *Header = (BITMAPINFOHEADER *)(Data + sizeof(*File));

    memset(Data, 0, BMP_SIZE);
    File->bfType = 0x4d42;
    File->bfSize = BMP_SIZE;
    File->bfOffBits = sizeof(*File) + sizeof(*Header);
    Header->biSize = sizeof(*Header);
    Header->biWidth = Width;
    Header->biHeight = 1;
    Header->biPlanes = 1;
    Header->biBitCount = 24;
    Header->biSizeImage = 4;
}

static ULONGLONG StreamPosition(IWICStream *Stream)
{
    LARGE_INTEGER Zero;
    ULARGE_INTEGER Position;

    Zero.QuadPart = 0;
    Position.QuadPart = ~0ull;
    IWICStream_Seek(Stream, Zero, STREAM_SEEK_CUR, &Position);
    return Position.QuadPart;
}

static void TestLookup_(int Line, BYTE *Data, DWORD Size, LONG Seek, BOOL ExpectedMatch,
                        HRESULT ExpectedCreate, UINT ExpectedWidth)
{
    IWICStream *Stream = NULL;
    IWICBitmapDecoder *Decoder = NULL;
    IWICBitmapFrameDecode *Frame = NULL;
    IWICBitmapDecoderInfo *Info = NULL;
    IWICComponentInfo *Component = NULL;
    LARGE_INTEGER Move;
    BOOL Matches = 99;
    UINT Width = 0, Height = 0;
    HRESULT hr;

    hr = IWICImagingFactory_CreateStream(Factory, &Stream);
    ok_(__FILE__, Line)(hr == S_OK, "CreateStream returned 0x%08lx\n", hr);
    if (FAILED(hr))
        return;
    hr = IWICStream_InitializeFromMemory(Stream, Data, Size);
    ok_(__FILE__, Line)(hr == S_OK, "InitializeFromMemory returned 0x%08lx\n", hr);
    Move.QuadPart = Seek;
    hr = IWICStream_Seek(Stream, Move, STREAM_SEEK_SET, NULL);
    ok_(__FILE__, Line)(hr == S_OK, "Seek returned 0x%08lx\n", hr);

    hr = IWICImagingFactory_CreateComponentInfo(Factory, &CLSID_WICBmpDecoder, &Component);
    ok_(__FILE__, Line)(hr == S_OK, "CreateComponentInfo returned 0x%08lx\n", hr);
    if (SUCCEEDED(hr))
    {
        hr = IWICComponentInfo_QueryInterface(Component, &IID_IWICBitmapDecoderInfo, (void **)&Info);
        ok_(__FILE__, Line)(hr == S_OK, "QueryInterface returned 0x%08lx\n", hr);
        if (SUCCEEDED(hr))
        {
            hr = IWICBitmapDecoderInfo_MatchesPattern(Info, (IStream *)Stream, &Matches);
            ok_(__FILE__, Line)(hr == S_OK, "MatchesPattern returned 0x%08lx\n", hr);
            ok_(__FILE__, Line)(Matches == ExpectedMatch, "MatchesPattern gave %d, expected %d\n", Matches, ExpectedMatch);
            ok_(__FILE__, Line)(StreamPosition(Stream) == (ULONGLONG)Seek, "MatchesPattern left the stream at %lu, expected %ld\n",
                                (ULONG)StreamPosition(Stream), Seek);
            IWICBitmapDecoderInfo_Release(Info);
        }
        IWICComponentInfo_Release(Component);
    }

    hr = IWICStream_Seek(Stream, Move, STREAM_SEEK_SET, NULL);
    ok_(__FILE__, Line)(hr == S_OK, "Seek returned 0x%08lx\n", hr);
    hr = IWICImagingFactory_CreateDecoderFromStream(Factory, (IStream *)Stream, NULL, WICDecodeMetadataCacheOnDemand, &Decoder);
    ok_(__FILE__, Line)(hr == ExpectedCreate, "CreateDecoderFromStream returned 0x%08lx, expected 0x%08lx\n", hr, ExpectedCreate);
    if (SUCCEEDED(hr))
    {
        hr = IWICBitmapDecoder_GetFrame(Decoder, 0, &Frame);
        ok_(__FILE__, Line)(hr == S_OK, "GetFrame returned 0x%08lx\n", hr);
        if (SUCCEEDED(hr))
        {
            hr = IWICBitmapFrameDecode_GetSize(Frame, &Width, &Height);
            ok_(__FILE__, Line)(hr == S_OK, "GetSize returned 0x%08lx\n", hr);
            ok_(__FILE__, Line)(Width == ExpectedWidth, "Width is %u, expected %u\n", Width, ExpectedWidth);
            IWICBitmapFrameDecode_Release(Frame);
        }
        IWICBitmapDecoder_Release(Decoder);
    }
    else
    {
        ok_(__FILE__, Line)(StreamPosition(Stream) == (ULONGLONG)Seek, "A failed lookup left the stream at %lu, expected %ld\n",
                            (ULONG)StreamPosition(Stream), Seek);
    }
    IWICStream_Release(Stream);
}
#define TestLookup(Data, Size, Seek, Match, Create, Width) TestLookup_(__LINE__, Data, Size, Seek, Match, Create, Width)

static void TestLookupPosition(void)
{
    static BYTE Plain[BMP_SIZE], Shifted[4 + BMP_SIZE], Double[2 * BMP_SIZE], Tail[BMP_SIZE + 2], Short[1] = { 'B' };

    FillBmp(Plain, 1);
    memset(Shifted, 0x55, 4);
    FillBmp(Shifted + 4, 1);
    FillBmp(Double, 1);
    FillBmp(Double + BMP_SIZE, 2);
    FillBmp(Tail, 1);
    Tail[BMP_SIZE] = 'B';
    Tail[BMP_SIZE + 1] = 'M';

    TestLookup(Plain, sizeof(Plain), 0, TRUE, S_OK, 1);
    TestLookup(Plain, sizeof(Plain), 1, TRUE, WINCODEC_ERR_COMPONENTNOTFOUND, 0);
    TestLookup(Plain, sizeof(Plain), 2, TRUE, WINCODEC_ERR_COMPONENTNOTFOUND, 0);
    TestLookup(Plain, sizeof(Plain), 54, TRUE, WINCODEC_ERR_COMPONENTNOTFOUND, 0);
    TestLookup(Plain, sizeof(Plain), 56, TRUE, WINCODEC_ERR_COMPONENTNOTFOUND, 0);
    /* With less data left than a signature needs, the signature is looked for at the start of the stream */
    TestLookup(Plain, sizeof(Plain), 57, TRUE, S_OK, 1);
    TestLookup(Plain, sizeof(Plain), 58, TRUE, S_OK, 1);

    TestLookup(Shifted, sizeof(Shifted), 0, FALSE, WINCODEC_ERR_COMPONENTNOTFOUND, 0);
    TestLookup(Shifted, sizeof(Shifted), 4, FALSE, WINCODEC_ERR_UNKNOWNIMAGEFORMAT, 0);
    TestLookup(Shifted, sizeof(Shifted), 5, FALSE, WINCODEC_ERR_COMPONENTNOTFOUND, 0);
    TestLookup(Shifted, sizeof(Shifted), 62, FALSE, WINCODEC_ERR_COMPONENTNOTFOUND, 0);

    TestLookup(Double, sizeof(Double), 0, TRUE, S_OK, 1);
    TestLookup(Double, sizeof(Double), 58, TRUE, S_OK, 1);
    TestLookup(Double, sizeof(Double), 59, TRUE, WINCODEC_ERR_COMPONENTNOTFOUND, 0);
    TestLookup(Double, sizeof(Double), 116, TRUE, S_OK, 1);

    TestLookup(Tail, sizeof(Tail), 58, TRUE, S_OK, 1);
    TestLookup(Tail, sizeof(Tail), 59, TRUE, S_OK, 1);
    TestLookup(Tail, sizeof(Tail), 60, TRUE, S_OK, 1);

    TestLookup(Short, sizeof(Short), 0, FALSE, WINCODEC_ERR_COMPONENTNOTFOUND, 0);
    TestLookup(Short, sizeof(Short), 1, FALSE, WINCODEC_ERR_COMPONENTNOTFOUND, 0);
}

static HRESULT InitializeBmp(BYTE *Data, DWORD Size)
{
    IWICStream *Stream = NULL;
    IWICBitmapDecoder *Decoder = NULL;
    HRESULT hr;

    hr = IWICImagingFactory_CreateStream(Factory, &Stream);
    if (FAILED(hr))
        return E_UNEXPECTED;
    hr = IWICStream_InitializeFromMemory(Stream, Data, Size);
    if (SUCCEEDED(hr))
        hr = CoCreateInstance(&CLSID_WICBmpDecoder, NULL, CLSCTX_INPROC_SERVER, &IID_IWICBitmapDecoder, (void **)&Decoder);
    if (FAILED(hr))
    {
        IWICStream_Release(Stream);
        return E_UNEXPECTED;
    }
    hr = IWICBitmapDecoder_Initialize(Decoder, (IStream *)Stream, WICDecodeMetadataCacheOnDemand);
    IWICBitmapDecoder_Release(Decoder);
    IWICStream_Release(Stream);
    return hr;
}

static void TestHeader_(int Line, DWORD HeaderSize, LONG Width, LONG Height, WORD Planes, WORD Bits,
                        DWORD Compression, HRESULT Expected)
{
    static BYTE Data[HEADER_ROOM];
    BITMAPFILEHEADER *File = (BITMAPFILEHEADER *)Data;
    BITMAPV5HEADER *Header = (BITMAPV5HEADER *)(Data + sizeof(*File));
    BITMAPCOREHEADER *Core = (BITMAPCOREHEADER *)(Data + sizeof(*File));
    HRESULT hr;

    memset(Data, 0, sizeof(Data));
    File->bfType = 0x4d42;
    File->bfSize = sizeof(Data);
    File->bfOffBits = sizeof(*File) + sizeof(*Header) + 1024;
    if (HeaderSize == sizeof(BITMAPCOREHEADER))
    {
        Core->bcSize = HeaderSize;
        Core->bcWidth = (WORD)Width;
        Core->bcHeight = (WORD)Height;
        Core->bcPlanes = Planes;
        Core->bcBitCount = Bits;
    }
    else
    {
        Header->bV5Size = HeaderSize;
        Header->bV5Width = Width;
        Header->bV5Height = Height;
        Header->bV5Planes = Planes;
        Header->bV5BitCount = Bits;
        Header->bV5Compression = Compression;
        Header->bV5RedMask = 0xf800;
        Header->bV5GreenMask = 0x07e0;
        Header->bV5BlueMask = 0x001f;
    }
    hr = InitializeBmp(Data, sizeof(Data));
    ok_(__FILE__, Line)(hr == Expected, "Header %lu, %ldx%ld, planes %u, bits %u, compression %lu: Initialize returned 0x%08lx, expected 0x%08lx\n",
                        HeaderSize, Width, Height, Planes, Bits, Compression, hr, Expected);
}
#define TestHeader(HeaderSize, Width, Height, Planes, Bits, Compression, Expected) \
    TestHeader_(__LINE__, HeaderSize, Width, Height, Planes, Bits, Compression, Expected)

static void TestBmpHeaders(void)
{
    static const WORD Accepted[] = { 1, 4, 8, 16, 24, 32, 64 };
    static const WORD Refused[] = { 0, 3, 7, 15, 48 };
    static const DWORD HeaderSizes[] = { sizeof(BITMAPCOREHEADER), sizeof(BITMAPINFOHEADER), sizeof(BITMAPV4HEADER), sizeof(BITMAPV5HEADER) };
    static BYTE Data[BMP_SIZE];
    HRESULT hr;
    UINT i;

    FillBmp(Data, 1);
    hr = InitializeBmp(Data, BMP_SIZE);
    ok(hr == S_OK, "Initialize returned 0x%08lx\n", hr);
    hr = InitializeBmp(Data, sizeof(BITMAPFILEHEADER) + 16);
    ok(hr == WINCODEC_ERR_STREAMREAD, "Initialize returned 0x%08lx\n", hr);
    hr = InitializeBmp(Data, sizeof(BITMAPFILEHEADER));
    ok(hr == WINCODEC_ERR_STREAMREAD, "Initialize returned 0x%08lx\n", hr);
    hr = InitializeBmp(Data, 2);
    ok(hr == WINCODEC_ERR_STREAMREAD, "Initialize returned 0x%08lx\n", hr);
    hr = InitializeBmp(Data, 1);
    ok(hr == WINCODEC_ERR_STREAMREAD, "Initialize returned 0x%08lx\n", hr);
    Data[0] = 'X';
    hr = InitializeBmp(Data, BMP_SIZE);
    ok(hr == S_OK, "Initialize returned 0x%08lx without the signature\n", hr);

    for (i = 0; i < ARRAYSIZE(HeaderSizes); i++)
        TestHeader(HeaderSizes[i], 2, 2, 1, 24, BI_RGB, S_OK);
    TestHeader(41, 2, 2, 1, 24, BI_RGB, WINCODEC_ERR_UNKNOWNIMAGEFORMAT);
    TestHeader(52, 2, 2, 1, 24, BI_RGB, WINCODEC_ERR_UNKNOWNIMAGEFORMAT);

    for (i = 0; i < ARRAYSIZE(Accepted); i++)
    {
        TestHeader(sizeof(BITMAPINFOHEADER), 2, 2, 1, Accepted[i], BI_RGB, S_OK);
        TestHeader(sizeof(BITMAPCOREHEADER), 2, 2, 1, Accepted[i], BI_RGB, S_OK);
        TestHeader(sizeof(BITMAPINFOHEADER), 2, 2, 1, Accepted[i], BI_RLE8, S_OK);
        TestHeader(sizeof(BITMAPINFOHEADER), 2, 2, 1, Accepted[i], BI_RLE4, S_OK);
        TestHeader(sizeof(BITMAPINFOHEADER), 2, 2, 1, Accepted[i], BI_BITFIELDS, S_OK);
        TestHeader(sizeof(BITMAPV5HEADER), 2, 2, 1, Accepted[i], BI_BITFIELDS, S_OK);
    }
    for (i = 0; i < ARRAYSIZE(Refused); i++)
    {
        TestHeader(sizeof(BITMAPINFOHEADER), 2, 2, 1, Refused[i], BI_RGB, WINCODEC_ERR_UNKNOWNIMAGEFORMAT);
        TestHeader(sizeof(BITMAPCOREHEADER), 2, 2, 1, Refused[i], BI_RGB, WINCODEC_ERR_UNKNOWNIMAGEFORMAT);
        TestHeader(sizeof(BITMAPINFOHEADER), 2, 2, 1, Refused[i], BI_RLE8, WINCODEC_ERR_UNKNOWNIMAGEFORMAT);
        TestHeader(sizeof(BITMAPINFOHEADER), 2, 2, 1, Refused[i], BI_RLE4, WINCODEC_ERR_UNKNOWNIMAGEFORMAT);
        TestHeader(sizeof(BITMAPINFOHEADER), 2, 2, 1, Refused[i], BI_BITFIELDS, WINCODEC_ERR_UNKNOWNIMAGEFORMAT);
        TestHeader(sizeof(BITMAPV5HEADER), 2, 2, 1, Refused[i], BI_BITFIELDS, WINCODEC_ERR_UNKNOWNIMAGEFORMAT);
    }

    TestHeader(sizeof(BITMAPINFOHEADER), 2, 2, 1, 24, BI_JPEG, WINCODEC_ERR_UNKNOWNIMAGEFORMAT);
    TestHeader(sizeof(BITMAPINFOHEADER), 2, 2, 1, 24, BI_PNG, WINCODEC_ERR_UNKNOWNIMAGEFORMAT);
    TestHeader(sizeof(BITMAPINFOHEADER), 2, 2, 1, 24, 6, WINCODEC_ERR_UNKNOWNIMAGEFORMAT);
    TestHeader(sizeof(BITMAPINFOHEADER), 2, 2, 1, 24, 99, WINCODEC_ERR_UNKNOWNIMAGEFORMAT);

    TestHeader(sizeof(BITMAPINFOHEADER), 0, 2, 1, 24, BI_RGB, WINCODEC_ERR_UNKNOWNIMAGEFORMAT);
    TestHeader(sizeof(BITMAPINFOHEADER), 2, 0, 1, 24, BI_RGB, WINCODEC_ERR_UNKNOWNIMAGEFORMAT);
    TestHeader(sizeof(BITMAPCOREHEADER), 0, 2, 1, 24, BI_RGB, WINCODEC_ERR_UNKNOWNIMAGEFORMAT);
    TestHeader(sizeof(BITMAPCOREHEADER), 2, 0, 1, 24, BI_RGB, WINCODEC_ERR_UNKNOWNIMAGEFORMAT);
    TestHeader(sizeof(BITMAPINFOHEADER), -2, 2, 1, 24, BI_RGB, WINCODEC_ERR_UNKNOWNIMAGEFORMAT);
    TestHeader(sizeof(BITMAPINFOHEADER), 2, -2, 1, 24, BI_RGB, S_OK);
    TestHeader(sizeof(BITMAPINFOHEADER), 2, 2, 0, 24, BI_RGB, S_OK);
    TestHeader(sizeof(BITMAPINFOHEADER), 2, 2, 2, 24, BI_RGB, S_OK);
    TestHeader(sizeof(BITMAPCOREHEADER), 2, 2, 0, 24, BI_RGB, S_OK);
}

START_TEST(DecoderStream)
{
    HRESULT hr;

    hr = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    ok(SUCCEEDED(hr), "CoInitializeEx returned 0x%08lx\n", hr);
    hr = CoCreateInstance(&CLSID_WICImagingFactory, NULL, CLSCTX_INPROC_SERVER, &IID_IWICImagingFactory, (void **)&Factory);
    ok(hr == S_OK, "CoCreateInstance returned 0x%08lx\n", hr);
    if (FAILED(hr))
    {
        CoUninitialize();
        return;
    }

    TestLookupPosition();
    TestBmpHeaders();

    IWICImagingFactory_Release(Factory);
    CoUninitialize();
}
