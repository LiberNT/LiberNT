/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Desktop duplication when an exclusive owner replaces the compositor
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <string.h>
static void *Copy(void *Destination, const void *Source, size_t Size);
#define WINE_NO_TRACE_MSGS
#define memcpy Copy
#include "dll/directx/wine/dxgi/duplication.c"
#undef memcpy
#include <stdio.h>

static UINT Checks, Failures;
#define CHECK(Test) do { ++Checks; if (!(Test)) { ++Failures; printf("FAIL %d: %s\n", __LINE__, #Test); } } while (0)

static UINT Requests;
static DXGI_SCANOUT_FRAME *Replace;
static NTSTATUS Ownership;

static void *Copy(void *Destination, const void *Source, size_t Size)
{
    memcpy(Destination, Source, Size);
    if (Replace && Source == Replace + 1)
    {
        InterlockedIncrement(&Replace->version);
        ++Replace->number;
        InterlockedIncrement(&Replace->version);
        Replace = NULL;
    }
    return Destination;
}

BOOL WINAPI SetEvent(HANDLE Event)
{
    CHECK(Event == &Requests);
    ++Requests;
    return TRUE;
}

BOOL WINAPI SetRect(RECT *Rect, int Left, int Top, int Right, int Bottom)
{
    *Rect = (RECT){Left, Top, Right, Bottom};
    return TRUE;
}

static RECT Area = { 1920, 0, 1924, 2 };

static HRESULT STDMETHODCALLTYPE GetDesc(IDXGIOutput *Output, DXGI_OUTPUT_DESC *Desc)
{
    memset(Desc, 0, sizeof(*Desc));
    Desc->DesktopCoordinates = Area;
    Desc->AttachedToDesktop = TRUE;
    return S_OK;
}

BOOL WINAPI EqualRect(const RECT *A, const RECT *B)
{
    return !memcmp(A, B, sizeof(*A));
}

NTSTATUS APIENTRY D3DKMTCheckVidPnExclusiveOwnership(const D3DKMT_CHECKVIDPNEXCLUSIVEOWNERSHIP *Query)
{
    return Ownership;
}

static LONG64 Published;
static NTSTATUS OpenStatus;

NTSTATUS APIENTRY D3DKMTOpenAdapterFromGdiDisplayName(D3DKMT_OPENADAPTERFROMGDIDISPLAYNAME *Open)
{
    if (!OpenStatus)
    {
        Open->hAdapter = 1;
        Open->VidPnSourceId = 2;
    }
    return OpenStatus;
}

LPWSTR WINAPI lstrcpynW(LPWSTR Target, LPCWSTR Source, int Count)
{
    *Target = 0;
    return Target;
}

int WINAPIV wsprintfW(LPWSTR Buffer, LPCWSTR Format, ...)
{
    *Buffer = 0;
    return 0;
}

HANDLE WINAPI CreateFileMappingW(HANDLE File, LPSECURITY_ATTRIBUTES Attributes, DWORD Protect,
                                 DWORD High, DWORD Low, LPCWSTR Name)
{
    return &Published;
}

LPVOID WINAPI MapViewOfFile(HANDLE Section, DWORD Access, DWORD High, DWORD Low, SIZE_T Size)
{
    return Section;
}

HANDLE WINAPI OpenFileMappingW(DWORD Access, BOOL Inherit, LPCWSTR Name)
{
    return NULL;
}

HANDLE WINAPI OpenEventW(DWORD Access, BOOL Inherit, LPCWSTR Name)
{
    return NULL;
}

BOOL WINAPI CloseHandle(HANDLE Handle)
{
    return TRUE;
}

DWORD WINAPI GetLastError(void)
{
    return ERROR_FILE_NOT_FOUND;
}

BOOL WINAPI BitBlt(HDC Target, int X, int Y, int Width, int Height, HDC Source, int Left, int Top, DWORD Operation)
{
    CHECK(Width == 4 && Height == 2 && Left == Area.left && Top == Area.top);
    memcpy(Target, Source, Width * Height * sizeof(DWORD));
    return TRUE;
}

BOOL WINAPI GdiFlush(void)
{
    return TRUE;
}

static void TestDesktop(IDXGIOutput *Output, NTSTATUS Status, LONG64 Generation)
{
    struct dxgi_output_duplication Duplication = {0};

    DWORD Desktop[8] = {0x204060}, Pixels[8] = {0}, Previous[8] = {0};

    Duplication.output = Output;
    Duplication.desktop = Area;
    Ownership = Status;
    Published = Generation;
    CHECK(dxgi_output_duplication_open_source(&Duplication, L"DISPLAY", 4, 2) == S_OK);
    CHECK(!Duplication.scanout && !Duplication.request);
    Duplication.screen_dc = (HDC)Desktop;
    Duplication.memory_dc = (HDC)Pixels;
    Duplication.desc.ModeDesc.Width = 4;
    Duplication.desc.ModeDesc.Height = 2;
    Duplication.stride = 4 * sizeof(DWORD);
    Duplication.bits = (BYTE *)Pixels;
    Duplication.previous = (BYTE *)Previous;
    CHECK(dxgi_output_duplication_capture(&Duplication));
    CHECK(Pixels[0] == 0xff204060);
    Desktop[7] = 0xff00;
    CHECK(dxgi_output_duplication_capture(&Duplication));
    CHECK(Pixels[7] == 0xff00ff00);
    CHECK(Duplication.dirty.left == 3 && Duplication.dirty.top == 1);
    CHECK(!dxgi_output_duplication_desktop_changed(&Duplication));
    if (Duplication.generation)
    {
        Published = 13;
        CHECK(dxgi_output_duplication_desktop_changed(&Duplication));
        Published = Generation;
        CHECK(dxgi_output_duplication_desktop_changed(&Duplication));
    }
}

int main(void)
{
    static IDXGIOutputVtbl Methods = { .GetDesc = GetDesc };
    IDXGIOutput Output = { &Methods };
    struct dxgi_output_duplication Duplication = {0};

    struct { DXGI_SCANOUT_FRAME Frame; DWORD Pixels[8]; } Shared = {0};
    LONG64 Generation = 0;
    DXGI_OUTDUPL_FRAME_INFO Info = {0};
    DWORD Bits[8] = {0};
    UINT Number = 0;

    TestDesktop(&Output, STATUS_SUCCESS, 0);
    TestDesktop(&Output, STATUS_GRAPHICS_PRESENT_OCCLUDED, 0);
    TestDesktop(&Output, STATUS_GRAPHICS_PRESENT_OCCLUDED, -8);
    TestDesktop(&Output, STATUS_GRAPHICS_PRESENT_UNOCCLUDED, 0);
    OpenStatus = STATUS_UNSUCCESSFUL;
    CHECK(dxgi_output_duplication_open_source(&Duplication, L"DISPLAY", 4, 2) == S_OK);
    OpenStatus = STATUS_SUCCESS;
    Published = 13;
    Ownership = STATUS_GRAPHICS_PRESENT_OCCLUDED;
    CHECK(dxgi_output_duplication_open_source(&Duplication, L"DISPLAY", 4, 2) == DXGI_ERROR_NOT_CURRENTLY_AVAILABLE);
    Ownership = STATUS_SUCCESS;

    memset(&Duplication, 0, sizeof(Duplication));
    Duplication.generation = &Generation;
    Duplication.ownership.hAdapter = 1;
    Duplication.ownership.VidPnSourceId = 2;
    Duplication.output = &Output;
    Duplication.desktop = Area;
    CHECK(!dxgi_output_duplication_desktop_changed(&Duplication));
    Ownership = STATUS_GRAPHICS_PRESENT_OCCLUDED;
    CHECK(dxgi_output_duplication_desktop_changed(&Duplication));
    Ownership = STATUS_SUCCESS;
    CHECK(dxgi_output_duplication_desktop_changed(&Duplication));
    Duplication.lost = FALSE;
    Generation = -9;
    CHECK(dxgi_output_duplication_desktop_changed(&Duplication));
    Duplication.lost = FALSE;
    Ownership = STATUS_GRAPHICS_PRESENT_OCCLUDED;
    Duplication.initial = Generation = 10;
    Duplication.scanout = &Shared.Frame;
    Duplication.request = &Requests;
    Duplication.bits = (BYTE *)Bits;
    Duplication.stride = 4 * sizeof(DWORD);
    Duplication.desc.ModeDesc.Width = 4;
    Duplication.desc.ModeDesc.Height = 2;
    CHECK(!dxgi_output_duplication_desktop_changed(&Duplication));
    CHECK(!dxgi_scanout_size(0, 1));
    CHECK(!dxgi_scanout_size(1, 0));
    CHECK(!dxgi_scanout_size(MAXDWORD, MAXDWORD));
    CHECK(dxgi_scanout_size(4, 2) == sizeof(Shared));
    CHECK(!dxgi_output_duplication_read_scanout(&Duplication, &Info, &Number));
    CHECK(!Requests);
    Shared.Frame.presented = 7;
    Shared.Frame.number = 2;
    CHECK(!dxgi_output_duplication_read_scanout(&Duplication, &Info, &Number));
    CHECK(Requests == 1);
    Shared.Frame.version = 1;
    CHECK(!dxgi_output_duplication_read_scanout(&Duplication, &Info, &Number));
    Shared.Frame.number = 7;
    Shared.Frame.time.QuadPart = 500;
    Shared.Pixels[0] = 0xff0000ff;
    Shared.Pixels[7] = 0xff00ff00;
    Shared.Frame.version = 2;
    CHECK(dxgi_output_duplication_read_scanout(&Duplication, &Info, &Number));
    CHECK(Number == 7 && Info.LastPresentTime.QuadPart == 500 && Info.AccumulatedFrames == 1);
    CHECK(!memcmp(Bits, Shared.Pixels, sizeof(Bits)));
    CHECK(Duplication.dirty_count == 1 && !Duplication.dirty.left && !Duplication.dirty.top);
    CHECK(Duplication.dirty.right == 4 && Duplication.dirty.bottom == 2);
    Duplication.last_frame = Number;
    Number = 0;
    CHECK(!dxgi_output_duplication_read_scanout(&Duplication, &Info, &Number));
    CHECK(Requests == 1);
    Shared.Frame.presented = Shared.Frame.number = 9;
    Replace = &Shared.Frame;
    CHECK(!dxgi_output_duplication_read_scanout(&Duplication, &Info, &Number));
    CHECK(!Replace);
    Shared.Frame.presented = 10;
    Shared.Frame.time.QuadPart = 600;
    CHECK(dxgi_output_duplication_read_scanout(&Duplication, &Info, &Number));
    CHECK(Number == 10 && Info.AccumulatedFrames == 3 && Info.LastPresentTime.QuadPart == 600);
    Duplication.last_frame = Number;
    Shared.Frame.presented = 11;
    Number = 0;
    CHECK(!dxgi_output_duplication_read_scanout(&Duplication, &Info, &Number));
    CHECK(Requests == 2);
    Shared.Frame.number = 11;
    Shared.Frame.presented = 12;
    Number = 0;
    CHECK(dxgi_output_duplication_read_scanout(&Duplication, &Info, &Number));
    CHECK(Number == 11 && Info.AccumulatedFrames == 1);
    Duplication.last_frame = MAXDWORD;
    Shared.Frame.presented = Shared.Frame.number = 1;
    Shared.Frame.masked = TRUE;
    Number = 0;
    CHECK(dxgi_output_duplication_read_scanout(&Duplication, &Info, &Number));
    CHECK(Number == 1 && Info.AccumulatedFrames == 1 && Info.ProtectedContentMaskedOut);
    Generation = 11;
    CHECK(dxgi_output_duplication_desktop_changed(&Duplication));
    Duplication.initial = Generation;
    Duplication.lost = FALSE;
    Duplication.frame_acquired = TRUE;
    Ownership = STATUS_SUCCESS;
    UINT Size = 0;
    RECT Dirty;
    CHECK(dxgi_output_duplication_GetFrameDirtyRects(&Duplication.IDXGIOutputDuplication_iface, sizeof(Dirty), &Dirty, &Size) == DXGI_ERROR_ACCESS_LOST);
    CHECK(dxgi_output_duplication_ReleaseFrame(&Duplication.IDXGIOutputDuplication_iface) == DXGI_ERROR_ACCESS_LOST);
    CHECK(!Duplication.frame_acquired);
    CHECK(dxgi_output_duplication_desktop_changed(&Duplication));
    printf("%u checks, %u failures\n", Checks, Failures);
    return Failures != 0;
}
