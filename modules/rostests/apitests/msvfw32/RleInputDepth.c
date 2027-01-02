/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The run length codec compresses frames of eight bits per pixel and refuses every other depth
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include <vfw.h>

#define WIDTH 16

typedef struct _TEST_FORMAT
{
    BITMAPINFOHEADER Header;
    RGBQUAD Colors[256];
} TEST_FORMAT;

static void
FillFormat(TEST_FORMAT *Format, WORD BitCount, DWORD Compression)
{
    ZeroMemory(Format, sizeof(*Format));
    Format->Header.biSize = sizeof(Format->Header);
    Format->Header.biWidth = WIDTH;
    Format->Header.biHeight = 1;
    Format->Header.biPlanes = 1;
    Format->Header.biBitCount = BitCount;
    Format->Header.biCompression = Compression;
}

static void
CheckDepth(HIC Codec, WORD BitCount, LONG Expected)
{
    TEST_FORMAT Input, Output;
    LONG Result;

    FillFormat(&Input, BitCount, BI_RGB);
    FillFormat(&Output, 8, BI_RLE8);

    Result = (LONG)ICCompressQuery(Codec, &Input, NULL);
    ok(Result == Expected, "%u bits: the query returned %ld, expected %ld\n", BitCount, Result, Expected);

    Result = (LONG)ICCompressQuery(Codec, &Input, &Output);
    ok(Result == Expected, "%u bits to 8: the query returned %ld, expected %ld\n", BitCount, Result, Expected);

    Result = (LONG)ICCompressBegin(Codec, &Input, &Output);
    ok(Result == Expected, "%u bits to 8: the start returned %ld, expected %ld\n", BitCount, Result, Expected);
    ICCompressEnd(Codec);

    Result = (LONG)ICCompressGetFormatSize(Codec, &Input);
    if (Expected == ICERR_OK)
        ok(Result == sizeof(TEST_FORMAT), "%u bits: the format size is %ld\n", BitCount, Result);
    else
        ok(Result == Expected, "%u bits: the format size is %ld, expected %ld\n", BitCount, Result, Expected);
}

START_TEST(RleInputDepth)
{
    HMODULE Module;
    FARPROC Handler;
    HIC Codec;

    Module = LoadLibraryW(L"msrle32.dll");
    if (Module == NULL)
    {
        skip("The run length codec is not installed\n");
        return;
    }

    Handler = GetProcAddress(Module, "DriverProc");
    ok(Handler != NULL, "The codec does not export its driver function\n");
    Codec = NULL;
    if (Handler != NULL)
    {
        Codec = ICOpenFunction(ICTYPE_VIDEO, mmioFOURCC('M', 'R', 'L', 'E'), ICMODE_COMPRESS, (DRIVERPROC)Handler);
    }
    ok(Codec != NULL, "The codec could not be opened\n");
    if (Codec != NULL)
    {
        CheckDepth(Codec, 8, ICERR_OK);
        CheckDepth(Codec, 1, ICERR_BADFORMAT);
        CheckDepth(Codec, 4, ICERR_BADFORMAT);
        CheckDepth(Codec, 16, ICERR_BADFORMAT);
        CheckDepth(Codec, 24, ICERR_BADFORMAT);
        CheckDepth(Codec, 32, ICERR_BADFORMAT);
        ICClose(Codec);
    }
    FreeLibrary(Module);
}
