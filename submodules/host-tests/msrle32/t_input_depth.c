/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The run length codec compresses frames of eight bits per pixel and refuses every other depth
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "dll/win32/msrle32/msrle32.c"
#include <hostcheck.h>
#include <string.h>

#define WIDTH 16

typedef struct _TEST_FORMAT
{
    BITMAPINFOHEADER Header;
    RGBQUAD Colors[256];
} TEST_FORMAT;

HGLOBAL WINAPI GlobalAlloc(UINT Flags, SIZE_T Size)
{
    return calloc(1, Size);
}

LPVOID WINAPI GlobalLock(HGLOBAL Memory)
{
    return Memory;
}

HGLOBAL WINAPI GlobalHandle(LPCVOID Memory)
{
    return (HGLOBAL)Memory;
}

BOOL WINAPI GlobalUnlock(HGLOBAL Memory)
{
    return TRUE;
}

HGLOBAL WINAPI GlobalFree(HGLOBAL Memory)
{
    free(Memory);
    return NULL;
}

HLOCAL WINAPI LocalAlloc(UINT Flags, SIZE_T Size)
{
    return calloc(1, Size ? Size : 1);
}

HLOCAL WINAPI LocalFree(HLOCAL Memory)
{
    free(Memory);
    return NULL;
}

int ros_dbg_log(enum __wine_debug_class Class, struct __wine_debug_channel *Channel, const char *File,
                const char *Function, const int Line, const char *Format, ...)
{
    return 0;
}

static void
FillFormat(TEST_FORMAT *Format, WORD BitCount, DWORD Compression)
{
    memset(Format, 0, sizeof(*Format));
    Format->Header.biSize = sizeof(Format->Header);
    Format->Header.biWidth = WIDTH;
    Format->Header.biHeight = 1;
    Format->Header.biPlanes = 1;
    Format->Header.biBitCount = BitCount;
    Format->Header.biCompression = Compression;
}

static void
CheckDepth(WORD BitCount, LRESULT Expected)
{
    TEST_FORMAT Input, Output;
    CodecInfo Codec = { FOURCC_MRLE };
    LRESULT Result;

    Codec.nPrevFrame = -1;
    FillFormat(&Input, BitCount, BI_RGB);

    Result = CompressQuery(&Codec, &Input.Header, NULL);
    HOST_CHECK_MSG(Result == Expected, "%u bits: the query returned %d, expected %d",
                   BitCount, (int)Result, (int)Expected);

    FillFormat(&Output, 8, BI_RLE8);
    Result = CompressQuery(&Codec, &Input.Header, &Output.Header);
    HOST_CHECK_MSG(Result == Expected, "%u bits to 8: the query returned %d, expected %d",
                   BitCount, (int)Result, (int)Expected);

    Result = CompressBegin(&Codec, &Input.Header, &Output.Header);
    HOST_CHECK_MSG(Result == Expected, "%u bits to 8: the start returned %d, expected %d",
                   BitCount, (int)Result, (int)Expected);
    CompressEnd(&Codec);

    Result = CompressGetFormat(&Codec, &Input.Header, NULL);
    if (Expected == ICERR_OK)
        HOST_CHECK_MSG(Result == sizeof(TEST_FORMAT), "%u bits: the format size is %d", BitCount, (int)Result);
    else
        HOST_CHECK_MSG(Result == Expected, "%u bits: the format size is %d, expected %d",
                       BitCount, (int)Result, (int)Expected);
}

int main(void)
{
    CheckDepth(8, ICERR_OK);
    CheckDepth(1, ICERR_BADFORMAT);
    CheckDepth(4, ICERR_BADFORMAT);
    CheckDepth(16, ICERR_BADFORMAT);
    CheckDepth(24, ICERR_BADFORMAT);
    CheckDepth(32, ICERR_BADFORMAT);
    return HOST_CHECK_DONE();
}
