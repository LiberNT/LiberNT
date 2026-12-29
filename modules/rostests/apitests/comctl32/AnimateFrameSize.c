/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test which frame size the animation control passes to a codec
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <wingdi.h>
#include <winuser.h>
#include <commctrl.h>
#include <vfw.h>

#define CODEC mmioFOURCC('t', 's', 't', '1')

typedef BOOL (VFWAPI *PIC_INSTALL)(DWORD, DWORD, LPARAM, LPSTR, UINT);
typedef BOOL (VFWAPI *PIC_REMOVE)(DWORD, DWORD, UINT);

static const ULONG FrameSizes[] = { 64, 192, 10 };
static ULONG Decompressed, LastSize;
static UCHAR LastByte;

static LRESULT CALLBACK
CodecProc(DWORD_PTR Id, HDRVR Driver, UINT Message, LPARAM Param1, LPARAM Param2)
{
    PBITMAPINFOHEADER Input = (PBITMAPINFOHEADER)Param1, Output = (PBITMAPINFOHEADER)Param2;
    ICDECOMPRESS *Parameters = (ICDECOMPRESS *)Param1;

    switch (Message)
    {
        case DRV_LOAD:
        case DRV_OPEN:
        case DRV_CLOSE:
        case DRV_ENABLE:
        case DRV_DISABLE:
        case DRV_FREE:
            return 1;
        case ICM_DECOMPRESS_QUERY:
        case ICM_DECOMPRESS_BEGIN:
        case ICM_DECOMPRESS_END:
            return ICERR_OK;
        case ICM_DECOMPRESS_GET_FORMAT:
            if (!Output)
                return sizeof(*Output);
            *Output = *Input;
            Output->biSize = sizeof(*Output);
            Output->biCompression = BI_RGB;
            Output->biBitCount = 24;
            Output->biSizeImage = 8 * 8 * 3;
            return ICERR_OK;
        case ICM_DECOMPRESS:
            Decompressed++;
            LastSize = Parameters->lpbiInput->biSizeImage;
            LastByte = *(PUCHAR)Parameters->lpInput;
            ZeroMemory(Parameters->lpOutput, 8 * 8 * 3);
            return ICERR_OK;
    }
    return ICERR_UNSUPPORTED;
}

static ULONG
BuildFile(PUCHAR Data)
{
    static const ULONG Main[] = { 100000, 0, 0, 0, _countof(FrameSizes), 0, 1, 256, 8, 8, 0, 0, 0, 0 };
    static const ULONG Stream[] = { mmioFOURCC('v', 'i', 'd', 's'), CODEC, 0, 0, 0, 1, 10, 0, _countof(FrameSizes), 256, 0, 0, 0, 0x00080008 };
    static const BITMAPINFOHEADER Format = { sizeof(Format), 8, 8, 1, 24, CODEC, 0x10000 };
    ULONG Size = 0, List, Movie, i;

#define PUT(Value) (*(PULONG)(Data + Size) = (Value), Size += sizeof(ULONG))
#define COPY(Value) (CopyMemory(Data + Size, &(Value), sizeof(Value)), Size += sizeof(Value))
    PUT(mmioFOURCC('R', 'I', 'F', 'F'));
    PUT(0);
    PUT(mmioFOURCC('A', 'V', 'I', ' '));
    PUT(mmioFOURCC('L', 'I', 'S', 'T'));
    PUT(4 + 8 + sizeof(Main) + 12 + 8 + sizeof(Stream) + 8 + sizeof(Format));
    PUT(mmioFOURCC('h', 'd', 'r', 'l'));
    PUT(mmioFOURCC('a', 'v', 'i', 'h'));
    PUT(sizeof(Main));
    COPY(Main);
    PUT(mmioFOURCC('L', 'I', 'S', 'T'));
    PUT(4 + 8 + sizeof(Stream) + 8 + sizeof(Format));
    PUT(mmioFOURCC('s', 't', 'r', 'l'));
    PUT(mmioFOURCC('s', 't', 'r', 'h'));
    PUT(sizeof(Stream));
    COPY(Stream);
    PUT(mmioFOURCC('s', 't', 'r', 'f'));
    PUT(sizeof(Format));
    COPY(Format);
    PUT(mmioFOURCC('L', 'I', 'S', 'T'));
    List = Size;
    PUT(0);
    Movie = Size;
    PUT(mmioFOURCC('m', 'o', 'v', 'i'));
    for (i = 0; i < _countof(FrameSizes); i++)
    {
        PUT(mmioFOURCC('0', '0', 'd', 'c'));
        PUT(FrameSizes[i]);
        FillMemory(Data + Size, FrameSizes[i], (UCHAR)(i + 1));
        Size += FrameSizes[i];
    }
    *(PULONG)(Data + List) = Size - Movie;
    *(PULONG)(Data + 4) = Size - 8;
    return Size;
}

START_TEST(AnimateFrameSize)
{
    static UCHAR Data[2048];
    WCHAR Directory[MAX_PATH], Path[MAX_PATH];
    INITCOMMONCONTROLSEX Controls = { sizeof(Controls), ICC_ANIMATE_CLASS };
    PIC_INSTALL Install;
    PIC_REMOVE Remove;
    HMODULE Module;
    DWORD Written;
    BOOL Result;
    HANDLE File;
    ULONG Size, i;
    HWND Window;

    Module = LoadLibraryW(L"msvfw32.dll");
    Install = (PIC_INSTALL)GetProcAddress(Module, "ICInstall");
    Remove = (PIC_REMOVE)GetProcAddress(Module, "ICRemove");
    ok(Install(ICTYPE_VIDEO, CODEC, (LPARAM)CodecProc, NULL, ICINSTALL_FUNCTION), "ICInstall failed\n");

    Size = BuildFile(Data);
    GetTempPathW(_countof(Directory), Directory);
    GetTempFileNameW(Directory, L"avi", 0, Path);
    File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    ok(WriteFile(File, Data, Size, &Written, NULL), "WriteFile failed with %lu\n", GetLastError());
    CloseHandle(File);

    InitCommonControlsEx(&Controls);
    Window = CreateWindowExW(0, ANIMATE_CLASSW, NULL, WS_POPUP | WS_VISIBLE | ACS_TIMER, 0, 0, 50, 50, NULL, NULL, NULL, NULL);
    ok(Window != NULL, "The control was not created: %lu\n", GetLastError());
    Result = (BOOL)SendMessageW(Window, ACM_OPENW, 0, (LPARAM)Path);
    if (!Result)
    {
        skip("The control does not use codecs\n");
    }
    else
    {
        for (i = 0; i < _countof(FrameSizes); i++)
        {
            Decompressed = LastSize = LastByte = 0;
            Result = (BOOL)SendMessageW(Window, ACM_PLAY, 1, MAKELPARAM(i, i));
            ok(Result == TRUE, "Frame %lu: ACM_PLAY returned %d\n", i, Result);
            ok(Decompressed != 0, "Frame %lu was not decompressed\n", i);
            ok(LastSize == FrameSizes[i], "Frame %lu: size %lu instead of %lu\n", i, LastSize, FrameSizes[i]);
            ok(LastByte == i + 1, "Frame %lu: the data of frame %u\n", i, LastByte);
        }
        SendMessageW(Window, ACM_OPENW, 0, 0);
    }
    DestroyWindow(Window);
    DeleteFileW(Path);
    Remove(ICTYPE_VIDEO, CODEC, 0);
}
