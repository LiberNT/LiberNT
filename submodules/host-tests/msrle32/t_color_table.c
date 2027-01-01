/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The run length codec reads no more colors than the pixels of a frame can name, and a full table when the count is zero
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "dll/win32/msrle32/msrle32.c"
#include <hostcheck.h>
#include <string.h>

#define WIDTH 8
#define TABLE_COLORS 300

typedef struct _TEST_FORMAT
{
    BITMAPINFOHEADER Header;
    RGBQUAD Colors[TABLE_COLORS];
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
FillFormat(TEST_FORMAT *Format, DWORD Compression, DWORD Colors)
{
    UINT Index;

    memset(Format, 0, sizeof(*Format));
    Format->Header.biSize = sizeof(Format->Header);
    Format->Header.biWidth = WIDTH;
    Format->Header.biHeight = 1;
    Format->Header.biPlanes = 1;
    Format->Header.biBitCount = 8;
    Format->Header.biCompression = Compression;
    Format->Header.biClrUsed = Colors;
    for (Index = 0; Index < TABLE_COLORS; Index++)
        Format->Colors[Index].rgbRed = (BYTE)Index;
}

static LRESULT
CompressFrame(DWORD Colors, BYTE *Frame, DWORD *FrameSize)
{
    static const BYTE Pixels[WIDTH] = { 255, 255, 255, 255, 255, 255, 255, 255 };
    TEST_FORMAT Input, Output;
    CodecInfo Codec = { FOURCC_RLE8 };
    ICCOMPRESS Request = { 0 };
    DWORD Flags = 0;
    LRESULT Result;

    FillFormat(&Input, BI_RGB, Colors);
    FillFormat(&Output, BI_RLE8, 256);
    Codec.nPrevFrame = -1;
    Request.dwFlags = ICCOMPRESS_KEYFRAME;
    Request.lpbiInput = &Input.Header;
    Request.lpInput = (LPVOID)Pixels;
    Request.lpbiOutput = &Output.Header;
    Request.lpOutput = Frame;
    Request.lpdwFlags = &Flags;
    Result = Compress(&Codec, &Request, sizeof(Request));
    *FrameSize = Output.Header.biSizeImage;
    CompressEnd(&Codec);
    return Result;
}

int main(void)
{
    static const BYTE Run[] = { WIDTH, 255 };
    BYTE Frame[256];
    DWORD Size;
    LRESULT Result;

    memset(Frame, 0, sizeof(Frame));
    Result = CompressFrame(256, Frame, &Size);
    HOST_CHECK_MSG(Result == ICERR_OK, "a frame with a full color table was refused");
    HOST_CHECK_MSG(!memcmp(Frame, Run, sizeof(Run)), "a frame with a full color table was packed wrong");

    memset(Frame, 0, sizeof(Frame));
    Result = CompressFrame(TABLE_COLORS, Frame, &Size);
    HOST_CHECK_MSG(Result == ICERR_OK, "a frame with more colors than pixel values was refused");
    HOST_CHECK_MSG(!memcmp(Frame, Run, sizeof(Run)), "a frame with more colors than pixel values was packed wrong");

    memset(Frame, 0, sizeof(Frame));
    Result = CompressFrame(0, Frame, &Size);
    HOST_CHECK_MSG(Result == ICERR_OK, "a frame that leaves the color count at zero was refused");
    HOST_CHECK_MSG(!memcmp(Frame, Run, sizeof(Run)), "a frame that leaves the color count at zero was packed wrong");

    Result = CompressFrame(16, Frame, &Size);
    HOST_CHECK_MSG(Result == ICERR_OK, "a frame with pixels outside its color table was refused");
    return HOST_CHECK_DONE();
}
